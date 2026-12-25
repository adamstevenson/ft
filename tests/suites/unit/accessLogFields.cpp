// field= and where=status>=500 over access logs: a regex for " 5\d\d " also matches response sizes such as 512.
#include "testCase.h"

namespace {
	// Three lines carry a 5xx status and three others a size that looks like one.
	void writeAccessLog(testCase& test) {
		const std::string day = " [10/Oct/2026:13:55:";
		const std::string browser = "\"Mozilla/5.0 (X11; Linux)\"";
		test.write("access.log", "# access log, rotated daily\n"
			"10.0.0.1 - -" + day + "36 -0700] \"GET /api/users?id=1 HTTP/1.1\" 200 512 \"-\" \"curl/8.0\" 12ms\n"
			"10.0.0.2 - -" + day + "37 -0700] \"GET /index.html HTTP/1.1\" 200 503 \"-\" " + browser + " 8ms\n"
			"10.0.0.3 - frank" + day + "38 -0700] \"POST /api/orders HTTP/1.1\" 502 0 \"-\" \"curl/8.0\" 1500ms\n"
			"10.0.0.4 - -" + day + "39 -0700] \"GET /api/orders?page=2 HTTP/1.1\" 503 - \"https://ex.com/\" "
			+ browser + " 0.250\n"
			"10.0.0.5 - -" + day + "40 -0700] \"GET /about HTTP/1.1\" 404 599 \"-\" " + browser + " 3ms\n"
			"10.0.0.3 - -" + day + "41 -0700] \"GET /api/users HTTP/1.1\" 500 120 \"-\" \"curl/8.0\" 1.2s\n");
	}

	void writePlainLog(testCase& test) {
		test.write("app.log", "level=error status=500 path=/api/x\nlevel=info status=200 path=/home\n");
	}

	void checkStart(testCase& test, const std::string& label, const Strings& arguments, const std::string& start) {
		const programAnswer run = test.ft(arguments);
		test.check(label, run.exit == 0 && text::startsWith(run.output, start), run.all());
	}

	void checkRefusal(testCase& test, const std::string& label, const Strings& arguments, const std::string& reason) {
		const programAnswer run = test.ft(arguments);
		test.check(label, run.exit == 1 && run.complains(reason), run.all());
	}

	void commonFormat(testCase& test) {
		test.write("common.log",
			"127.0.0.1 - bob [10/Oct/2000:13:55:36 -0700] \"GET /apache_pb.gif?x=1 HTTP/1.0\" 200 2326\n");
		const std::vector<std::pair<std::string, std::string>> fields = {{"ip", "127.0.0.1"}, {"user", "bob"},
			{"time", "10/Oct/2000:13:55:36 -0700"}, {"method", "GET"}, {"target", "/apache_pb.gif?x=1"},
			{"path", "/apache_pb.gif"}, {"query", "x=1"}, {"protocol", "HTTP/1.0"}, {"status", "200"}, {"bytes", "2326"}};
		std::string misread;
		for(const auto& [field, expected] : fields) {
			const programAnswer run = test.ft({"tally", "--field", field, "common.log"});
			const std::string start = "1 value of " + field + " from 1 access-log line, 1 distinct\n      1  "
				+ expected + "\n";
			if(run.exit != 0 || !text::startsWith(run.output, start)) misread += field + ": " + run.all();
		}
		test.check("field reads each field of a Common Log Format line", misread.empty(), misread);
		const programAnswer duration = test.ft({"stats", "--field", "duration", "common.log"});
		test.check("a Common Log Format line has no duration", duration.exit == 2
			&& text::startsWith(duration.output, "no values of duration in 1 access-log line"), duration.all());
	}

	void combinedFormat(testCase& test) {
		writeAccessLog(test);
		const programAnswer agents = test.ft({"tally", "--field", "agent", "access.log"});
		test.check("field reads the agent of a Combined Log Format line and notes the line that is none", agents.exit == 0
			&& text::startsWith(agents.output, "6 values of agent from 6 access-log lines, 2 distinct\n"
				"      3  Mozilla/5.0 (X11; Linux)\n      3  curl/8.0\n")
			&& agents.says("note: skipped 1 line not in an access-log format"), agents.all());
		checkStart(test, "field reads the referrer of a Combined Log Format line",
			{"tally", "--field", "referrer", "--where", "referrer!=-", "access.log"},
			"1 value of referrer from 1 of 6 access-log lines (where referrer!=-), 1 distinct\n      1  https://ex.com/\n");
		checkStart(test, "field reads a trailing duration in ms, s or decimal seconds as milliseconds",
			{"stats", "--field", "duration", "--stats", "count,sum,max", "access.log"},
			"6 values of duration from 6 access-log lines\ncount   6\nsum     2973\nmax     1500\n");
		checkStart(test, "stats field=bytes totals the size field, a - counting 0",
			{"stats", "--field", "bytes", "--stats", "count,sum", "access.log"},
			"6 values of bytes from 6 access-log lines\ncount   6\nsum     1734\n");
	}

	// Apache writes a quote inside a request, a referrer or an agent as \".
	void escapedQuotes(testCase& test) {
		const std::string lead = "10.0.0.1 - - [10/Oct/2026:13:55:36 -0700] ";
		test.write("quotes.log",
			lead + R"("GET /a?q=\"x\" HTTP/1.1" 200 5 "-" "agent \"one\" \\" 7ms)" + "\n"
			+ lead + R"("GET /b HTTP/1.1" 404 6 "" "plain")" + "\n"
			// In these two no quote ends the agent, nor the request.
			+ lead + R"("GET /c HTTP/1.1" 500 7 "-" "open \")" + "\n"
			+ lead + R"("GET /d\" 200 8)" + "\n");
		checkStart(test, "field reads an agent past the quotes in it", {"tally", "--field", "agent", "quotes.log"},
			"3 values of agent from 3 access-log lines, 3 distinct\n");
		const programAnswer agents = test.ft({"tally", "--field", "agent", "quotes.log"});
		test.check("the agent keeps its quotes and backslashes",
			agents.says(R"(agent \"one\" \\)") && agents.says("plain"), agents.all());
		const programAnswer queries = test.ft({"tally", "--field", "query", "--where", "status=200", "quotes.log"});
		test.check("field reads a request past the quotes in it", queries.says(R"(q=\"x\")"), queries.all());
		checkStart(test, "field reads the duration after an agent that ends in a backslash",
			{"stats", "--field", "duration", "--stats", "sum", "quotes.log"},
			"1 value of duration from 3 access-log lines\nsum     7\n");
	}

	void statusConditions(testCase& test) {
		writeAccessLog(test);
		checkStart(test, "the measured trap: a regex for a 5xx status also matches 5xx-looking sizes",
			{"tally", "--pattern", R"(^(\S+))", "--where", R"( 5\d\d )", "access.log"},
			R"(6 values from 6 of 7 lines (where / 5\d\d /), 5 distinct)");
		checkStart(test, "tally field=path where=status>=500 counts only the 5xx statuses, not the 5xx-looking sizes",
			{"tally", "--field", "path", "--where", "status>=500", "access.log"},
			"3 values of path from 3 of 6 access-log lines (where status>=500), 2 distinct\n      2  /api/orders\n"
			"      1  /api/users\n");
		checkStart(test, "tally field=ip where=status>=500 names the clients that got a server error",
			{"tally", "--field", "ip", "--where", "status>=500", "access.log"},
			"3 values of ip from 3 of 6 access-log lines (where status>=500), 2 distinct\n      2  10.0.0.3\n"
			"      1  10.0.0.4\n");
		checkStart(test, "stats takes where, and status=5xx matches any status from 500 to 599",
			{"stats", "--field", "bytes", "--where", "status=5xx", "--stats", "sum", "access.log"},
			"3 values of bytes from 3 of 6 access-log lines (where status=5xx)\nsum     120\n");
		const programAnswer both = test.ft({"tally", "--field", "ip", "--where", "status>=500, method=GET", "access.log"});
		test.check("where with two field conditions keeps the lines where both hold", both.exit == 0
			&& text::startsWith(both.output,
				"2 values of ip from 2 of 6 access-log lines (where status>=500, method=GET), 2 distinct")
			&& both.says("10.0.0.3") && both.says("10.0.0.4"), both.all());
		const programAnswer searched = test.ft({"grep", "--where", "status>=500", "curl", "access.log"});
		test.check("grep where takes field conditions", searched.exit == 0
			&& text::startsWith(searched.output, "2 matching lines in access.log (where status>=500)\n")
			&& !searched.says("10.0.0.1"), searched.all());
	}

	void textConditions(testCase& test) {
		writeAccessLog(test);
		checkStart(test, "path=/api/* is a prefix match on the path, query left out",
			{"tally", "--field", "path", "--where", "path=/api/*", "access.log"},
			"4 values of path from 4 of 6 access-log lines (where path=/api/*), 2 distinct\n      2  /api/orders\n"
			"      2  /api/users\n");
		checkStart(test, "where_not takes field conditions too",
			{"tally", "--field", "path", "--where-not", "path=/api/*", "access.log"},
			"2 values of path from 2 of 6 access-log lines (where not path=/api/*), 2 distinct");
		checkStart(test, "a text field condition folds case with ignore_case",
			{"tally", "-i", "--field", "method", "--where", "method=post", "access.log"},
			"1 value of method from 1 of 6 access-log lines (where method=post), 1 distinct\n      1  post\n");
		const programAnswer pattern = test.ft({"tally", "--field", "path", "--pattern", R"(^/(\w*))", "access.log"});
		test.check("tally applies a pattern beside an access-log field to that field",
			pattern.exit == 0 && pattern.says(R"( values of ^/(\w*) in path from )"), pattern.all());
	}

	void noAccessLog(testCase& test) {
		writeAccessLog(test);
		writePlainLog(test);
		const programAnswer none = test.ft({"tally", "--field", "status", "app.log"});
		test.check("field over lines that are no access log says so and shows the first lines", none.exit == 2 && none.output
			== "no access-log lines in 2 lines; field reads the Common and Combined Log Formats\n"
				"first lines of app.log, to fit the pattern to:\nlevel=error status=500 path=/api/x\n"
				"level=info status=200 path=/home\n", none.output);
		checkStart(test, "a field-shaped where on lines that are no access log matches as the PCRE it always was",
			{"tally", "--pattern", R"(path=(\S+))", "--where", "status=500", "app.log"},
			"1 value from 1 of 2 lines (where status=500), 1 distinct\n      1  /api/x\n");
		const programAnswer pattern = test.ft({"tally", "--pattern", R"(^(\S+))", "--where", "path=/api/(users|orders)",
			"access.log"});
		test.check("a where with PCRE metacharacters in its value stays a PCRE", pattern.exit == 2
			&& text::startsWith(pattern.output, "no values in 0 of 7 lines (where /path=/api/(users|orders)/)"), pattern.all());
	}

	void refusals(testCase& test) {
		writeAccessLog(test);
		checkRefusal(test, "tally refuses a field an access log has not, naming those it has",
			{"tally", "--field", "size", "access.log"},
			"field takes ip, user, time, method, target, path, query, protocol, status, bytes, referrer, agent, duration,"
			" not 'size'");
		checkRefusal(test, "stats refuses a field that is not a number", {"stats", "--field", "path", "access.log"},
			"field takes status, bytes, duration");
		checkRefusal(test, "stats refuses field with pattern", {"stats", "--field", "bytes", "--pattern", "x", "access.log"},
			"give field or pattern, not both");
	}

	const testGroup GROUP("unit", {{"access-log fields of the common format", commonFormat},
		{"access-log fields of the combined format", combinedFormat}, {"access-log fields with quotes", escapedQuotes},
		{"access-log conditions on the status", statusConditions}, {"access-log conditions on texts", textConditions},
		{"access-log fields of another log", noAccessLog}, {"access-log fields refused", refusals}});
}
