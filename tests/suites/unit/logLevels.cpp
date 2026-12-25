// Log levels as tail and show count them: read from the level field, by entry and not by line, with the root causes.
#include "testCase.h"

namespace {
	// A level word inside the message is text the line quotes: the last line mentions "ERROR [E733]" and is a WARN, so the
	// last ERROR line is the one of E219.
	const Strings FEED = {"INFO|session refreshed", "INFO|session refreshed", "INFO|job finished",
		"ERROR|[E342] queue full",
		"WARN|slow request 1183ms", "INFO|job finished",
		"INFO|job finished", "INFO|session refreshed", "WARN|slow request 2275ms",
		"WARN|slow request 2502ms", "INFO|export queued", "INFO|cache warmed", "ERROR|[E417] certificate rejected",
		"WARN|slow request 2139ms", "WARN|slow request 3844ms", "INFO|cache warmed", "INFO|session refreshed",
		"INFO|session refreshed", "INFO|session refreshed", "INFO|session refreshed", "ERROR|[E219] upstream reset",
		"INFO|job finished", "INFO|session refreshed", "INFO|cache warmed", "INFO|job finished", "WARN|slow request 1792ms",
		"INFO|session refreshed", "INFO|session refreshed", "INFO|export queued",
		"INFO|session refreshed", "INFO|job accepted",
		"ERROR|[E861] queue full", "INFO|job finished",
		"INFO|export queued", "WARN|slow request 1132ms", "INFO|export queued",
		"ERROR|[E219] upstream reset", "INFO|export queued", "INFO|job finished", "INFO|cache warmed", "INFO|job finished",
		"INFO|job finished", "WARN|retrying export after ERROR [E733] certificate rejected"};

	std::string levelLog() {
		std::string log;
		int minute = 0;
		for(const std::string& entry : FEED) {
			const Strings parts = text::split("|", entry);
			log += text::format("2026-12-08 22:%02d:00 %-5s %s\n", minute, parts[0].c_str(), parts[1].c_str());
			minute++;
		}
		return log;
	}

	void tailLevels(testCase& test) {
		test.write("app.log", levelLog());
		const programAnswer run = test.ft({"tail", "app.log"});
		test.check("tail counts a WARN line that quotes an ERROR as a WARN", run.says("levels: 5 ERROR, 8 WARN, 30 INFO\n"),
			run.all());
		test.check("tail names the last line of each level present, by line number",
			run.says("last ERROR (line 37): ERROR [E219] upstream reset\n")
			&& run.says("last WARN (line 43): WARN  retrying export after ERROR [E733] certificate rejected\n")
			&& run.says("last INFO (line 42): INFO  job finished\n") && !run.says("last PHP"), run.output);
		test.append("app.log", "2026-12-08 23:00:00 INFO  export queued\n2026-12-08 23:00:01 ERROR [E900] disk full\n");
		const programAnswer later = test.ft({"tail", "app.log"});
		test.check("a later tail read numbers its lines from the start of the file",
			later.says("last ERROR (line 45): ERROR [E900] disk full\n"), later.all());
		const programAnswer recorded = test.ft({"--records", "tail", "--cursor", "records", "app.log"});
		const Json record = recorded.json();
		test.check("tail keeps the last-line summary out of its data", !text::contains(record["data"].text(), "last ERROR")
			&& text::contains(record["output"].text(), "last ERROR (line 45)"), recorded.output);
	}

	void levelFields(testCase& test) {
		test.write("formats.log",
			"2026/12/08 22:18:51 [error] 1#0: *1 FastCGI sent in stderr: \"PHP message: PHP Fatal error:  boom\"\n"
			"[08-Dec-2026 22:18:51 UTC] PHP Warning:  Undefined index in /srv/a.php on line 3\n"
			"[2026-12-08 22:18:52] production.ERROR: payment failed\n"
			"{\"level\":\"error\",\"msg\":\"timeout\"}\n"
			"INFO: saved after a WARN earlier\n");
		const programAnswer run = test.ft({"tail", "formats.log"});
		test.check("tail reads the level field of nginx, PHP, Monolog, JSON and bare lines",
			run.says("levels: 2 ERROR, 1 INFO, 1 PHP Fatal, 1 PHP Warning\n"), run.all());
	}

	void shownLevels(testCase& test) {
		test.write("app.log", levelLog());
		const programAnswer whole = test.ft({"show", "app.log"});
		test.check("show ends the header of a log with its level counts and where the worst level starts and ends",
			text::endsWith(whole.verdict(), "; 5 ERROR (first line 4 at 2026-12-08 22:03:00, last line 37), 8 WARN, 30 INFO"),
			whole.all());
		const programAnswer range = test.ft({"show", "app.log", "30", "43"});
		test.check("show counts only the levels of the range it read",
			text::endsWith(range.verdict(), "; 2 ERROR (first line 32 at 2026-12-08 22:31:00, last line 37), 2 WARN, 10 INFO"),
			range.output);
		const programAnswer few = test.ft({"show", "app.log", "1", "4"});
		test.check("show adds no level counts for a range of fewer than five log lines", few.exit == 0
			&& !few.says(" ERROR ("), few.all());
		const programAnswer hex = test.ft({"show", "--hex", "--bytes", "200", "app.log"});
		const programAnswer bytes = test.ft({"show", "--bytes", "500", "app.log"});
		test.check("show adds no level counts to a hex dump or a byte range",
			hex.exit == 0 && bytes.exit == 0 && !hex.says(" ERROR (") && !bytes.says(" ERROR ("), hex.all() + bytes.all());
	}

	void noLogs(testCase& test) {
		std::string source = "<?php\n";
		std::string csv = "when,level,message\n";
		for(int number = 1; number <= 20; number++) {
			const std::string digits = std::to_string(number);
			source += "error_log('ERROR [E" + digits + "] failed at 2026-12-08 22:18:51');\n";
			csv += "2026-12-08 22:18:" + digits + ",ERROR,failed " + digits + "\n";
		}
		test.write("logger.php", source);
		test.write("events.csv", csv);
		const programAnswer script = test.ft({"show", "logger.php"});
		const programAnswer table = test.ft({"show", "events.csv"});
		test.check("show adds no level counts to a PHP file or a CSV that mention levels", script.exit == 0 && table.exit == 0
			&& !script.says(" ERROR (") && !table.says(" ERROR ("), script.output + table.output);
	}

	// A stack trace belongs to the entry above it. Two ERRORs end in the same nested Caused by, two carry no trace, one
	// has an exception but no Caused by, and a WARN's trace is not an ERROR's.
	const std::string TRACES = "2026-12-09 10:00:00 INFO  started\n"
		"2026-12-09 10:00:01 ERROR request failed\n"
		"java.lang.RuntimeException: wrapper\n\tat a.B.c(B.java:1)\n"
		"Caused by: java.sql.SQLException: pool exhausted\n\tat d.E.f(E.java:2)\n"
		"Caused by: java.net.SocketTimeoutException: read timed out\n\tat g.H.i(H.java:3)\n\t... 5 more\n"
		"2026-12-09 10:00:02 ERROR request failed\n"
		"java.lang.RuntimeException: wrapper\nCaused by: java.net.SocketTimeoutException: connect timed out\n"
		"2026-12-09 10:00:03 ERROR disk full on /var\n"
		"2026-12-09 10:00:04 ERROR disk full on /var\n"
		"2026-12-09 10:00:05 WARN  retrying\n"
		"java.io.IOException: flaky\n\tat x.Y.z(Y.java:9)\nCaused by: java.net.SocketTimeoutException: slow\n"
		"2026-12-09 10:00:06 ERROR job crashed\n"
		"java.lang.IllegalStateException: bad state\n\tat q.R.s(R.java:4)\n"
		"2026-12-09 10:00:07 INFO  done\n";
	const std::string CAUSES = "note: ERROR entries by root cause: 2 java.net.SocketTimeoutException,"
		" 2 \"disk full on /var\", 1 java.lang.IllegalStateException\n";

	void entriesWithTraces(testCase& test) {
		test.write("server.log", TRACES);
		const programAnswer shown = test.ft({"show", "server.log"});
		test.check("show counts log entries, not the lines of their traces",
			text::endsWith(shown.verdict(), "; 5 ERROR (first line 2 at 2026-12-09 10:00:01, last line 19), 1 WARN, 2 INFO"),
			shown.all());
		test.check("show tallies ERROR entries by root cause, WARN traces left out", shown.says(CAUSES), shown.output);
		const programAnswer tailed = test.ft({"tail", "server.log"});
		test.check("tail counts entries by level and tallies the ERROR causes",
			tailed.says("levels: 5 ERROR, 1 WARN, 2 INFO\n") && tailed.says(CAUSES), tailed.all());
		const programAnswer crashes = test.ft({"tail", "--cursor", "crashes", "--pattern", "job crashed", "server.log"});
		test.check("tail with a pattern keeps the trace of an entry it matches",
			crashes.exit == 0 && crashes.says("bad state") && !crashes.says("disk full"), crashes.all());
		test.write("plain.log", "2026-12-09 10:00:00 ERROR a\n2026-12-09 10:00:01 ERROR b\n2026-12-09 10:00:02 INFO c\n"
			"2026-12-09 10:00:03 INFO d\n2026-12-09 10:00:04 INFO e\n");
		const programAnswer plain = test.ft({"show", "plain.log"});
		test.check("show adds no cause tally when no ERROR has a trace",
			plain.says("; 2 ERROR (") && !plain.says("root cause"), plain.output);
	}

	const testGroup GROUP("unit", {{"log levels in tail", tailLevels}, {"log levels of several formats", levelFields},
		{"log levels in show", shownLevels}, {"log levels in what is no log", noLogs},
		{"log entries with traces", entriesWithTraces}});
}
