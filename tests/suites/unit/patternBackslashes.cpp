// A pattern that matched nothing and has a doubled backslash before a regex escape, as JSON escaped twice gives, runs
// once more with it read as one, and the answer says so.
#include "regex.h"
#include "testCase.h"

namespace {
	const std::string READ_AS = R"( (read \\d as \d: the pattern had doubled backslashes))";
	const std::string NOTHING_EITHER = R"(; read with \d for \\d it matches nothing either)" "\n";

	void writeLog(testCase& test) {
		test.write("run.log", "took 12s\nok 3\ntook 7s\n");
	}

	void inGrep(testCase& test) {
		writeLog(test);
		test.write("literal.txt", R"(path a\d here)" "\n");
		const programAnswer twice = test.ft({"grep", R"(took \\d+s)", "run.log"});
		test.check("grep that matched nothing reads a doubled backslash as one and says so in its verdict", twice.exit == 0
			&& text::startsWith(twice.output, "2 matching lines in run.log" + READ_AS + "\n1:took 12s\n"), twice.all());
		const programAnswer once = test.ft({"grep", R"(a\\d)", "literal.txt"});
		test.check("grep that matched with a doubled backslash is never read again",
			once.exit == 0 && text::startsWith(once.output, "1 matching line in literal.txt\n"), once.all());
		const programAnswer none = test.ft({"grep", R"(zz\\d)", "run.log"});
		test.check("grep whose retry also matches nothing answers as before, with the note", none.exit == 2
			&& text::startsWith(none.output, R"(no match for zz\\d in run.log)" + NOTHING_EITHER + "first lines of run.log"),
			none.all());
		const programAnswer where = test.ft({"grep", "-c", "--where", R"(\\d$)", "ok", "run.log"});
		test.check("grep reads a doubled backslash in where as one", where.exit == 0
			&& where.says(R"((where /\d$/))" + READ_AS + "\n") && where.says("run.log: 1 matching line"), where.all());
		const programAnswer recorded = test.ft({"--records", "grep", R"(took \\d+s)", "run.log"});
		const Json record = recorded.json();
		const std::string verdict = record["verdict"].text();
		test.check("grep's retried record carries the clause in its verdict and output alike", record["exit"] == Json(0)
			&& verdict == "2 matching lines in run.log" + READ_AS && text::startsWith(record["output"].text(), verdict + "\n")
			&& record["data"] == Json("took 12s\ntook 7s\n"), recorded.output);
	}

	void inTallyAndStats(testCase& test) {
		writeLog(test);
		const programAnswer tallied = test.ft({"tally", "--pattern", R"(took (\\d+))", "run.log"});
		test.check("tally reads a doubled backslash in its pattern as one", tallied.exit == 0
			&& text::startsWith(tallied.output, "2 values from 3 lines, 2 distinct" + READ_AS + "\n"), tallied.all());
		const programAnswer where = test.ft({"tally", "--where", R"(\\d+s$)", "run.log"});
		test.check("tally reads a doubled backslash in where as one", where.exit == 0
			&& text::startsWith(where.output, "2 values from 2 of 3 lines") && where.says(READ_AS), where.all());
		const programAnswer none = test.ft({"tally", "--pattern", R"(gone (\\d+))", "run.log"});
		test.check("tally whose retry finds nothing either says so after its sentence",
			none.exit == 2 && text::startsWith(none.output, "no values in 3 lines" + NOTHING_EITHER), none.output);
		const programAnswer stats = test.ft({"stats", "--pattern", R"(took (\\d+))", "run.log"});
		test.check("stats reads a doubled backslash in its pattern as one", stats.exit == 0
			&& text::startsWith(stats.output, "2 numbers from 3 lines" + READ_AS + "\n")
			&& regex::matches(R"(~^sum\s+19$~m)", stats.output), stats.all());
	}

	void nearMisses(testCase& test) {
		test.write("pay.log", "charge took 120ms\ncharge took 0.4s\ncharge took 98ms\ncharge took 1.2s\ncharge took 77ms\n"
			"charge took 2.5s\n");
		const programAnswer run = test.ft({"grep", "--queries", "pay.log"}, {.input = "took (\\d+)ms\ncharge\n"});
		test.check("grep of several patterns notes the near misses of the one that has them, by name", run.exit == 0
			&& text::contains(run.verdict(),
				R"(; took (\d+)ms: 3 more lines hold "took " but not the whole pattern, e.g. pay.log:2)"), run.all());
	}

	const testGroup GROUP("unit", {{"doubled backslashes in grep", inGrep},
		{"doubled backslashes in tally and stats", inTallyAndStats}, {"near misses of several patterns", nearMisses}});
}
