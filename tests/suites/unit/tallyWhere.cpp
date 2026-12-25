// where and where_not in tally and grep, and the first lines of the input that a search without a match answers with.
#include "regex.h"
#include "testCase.h"

namespace {
	void writeAccessLog(testCase& test) {
		test.write("access.log", "1.1.1.1 GET 200\n1.1.1.1 GET 500\n2.2.2.2 GET 503\n3.3.3.3 GET 404\n2.2.2.2 GET 502\n");
	}

	void inTally(testCase& test) {
		writeAccessLog(test);
		const programAnswer kept = test.ft({"tally", "--pattern", R"(^(\S+))", "--where", R"( 5\d\d$)", "access.log"});
		test.check("tally where counts only the lines that also match it", kept.exit == 0
			&& text::startsWith(kept.output, R"(3 values from 3 of 5 lines (where / 5\d\d$/), 2 distinct)")
			&& regex::matches(R"(~^\s+2  2\.2\.2\.2$~m)", kept.output) && !kept.says("3.3.3.3"), kept.all());
		const programAnswer dropped = test.ft({"tally", "--pattern", R"(^(\S+))", "--where-not", R"( 5\d\d$)", "access.log"});
		test.check("tally where_not leaves out the lines that match it", dropped.exit == 0
			&& text::startsWith(dropped.output, R"(2 values from 2 of 5 lines (where not / 5\d\d$/), 2 distinct)")
			&& !dropped.says("2.2.2.2"), dropped.all());
		const programAnswer none = test.ft({"tally", "--where", "POST", "access.log"});
		test.check("tally where that keeps no line counts nothing, exit 2", none.exit == 2
			&& text::startsWith(none.output, "no values in 0 of 5 lines (where /POST/)"), none.all());
	}

	void inGrep(testCase& test) {
		writeAccessLog(test);
		const programAnswer kept = test.ft({"grep", "--where", R"(^2\.)", R"( 5\d\d$)", "access.log"});
		test.check("grep where keeps only the matches that also match it, and names it in the verdict", kept.exit == 0
			&& text::startsWith(kept.output, "2 matching lines in access.log (where /^2\\./)\n") && !kept.says("1.1.1.1"),
			kept.all());
		const programAnswer dropped = test.ft({"grep", "-c", "--where-not", R"(^2\.)", R"( 5\d\d$)", "access.log"});
		test.check("grep where_not drops the matches that match it", dropped.exit == 0
			&& dropped.says(R"(1 matching line (where not /^2\./))") && dropped.says("access.log: 1 matching line"),
			dropped.all());
		const programAnswer around = test.ft({"grep", "-i", "-C", "1", "--where", "get 503", R"(^2\.)", "access.log"});
		test.check("grep where folds case with ignore_case and holds with context",
			around.exit == 0 && around.says("\n3:2.2.2.2 GET 503") && !around.says("\n5:"), around.all());
		const programAnswer none = test.ft({"grep", "--where", "POST", "GET", "access.log"});
		test.check("grep where that keeps no match says so, with the first lines", none.exit == 2
			&& text::startsWith(none.output, "no match for GET in access.log (where /POST/)\nfirst lines of access.log, to fit"
				" the pattern to:\n1.1.1.1 GET 200\n1.1.1.1 GET 500\n"), none.output);
		const programAnswer refused = test.ft({"grep", "--where", "x", "--multiline", "GET", "access.log"});
		test.check("grep refuses where with multiline", refused.exit == 1 && refused.complains("do not go with multiline"),
			refused.errors);
	}

	// The next call can fit its pattern to them.
	void firstLines(testCase& test) {
		const std::string longLine = "9.9.9.9 \"GET /" + text::repeat("x", 300) + "\" 200";
		test.write("web-1.log", "\n1.1.1.1 \"GET /a\" 200\n" + longLine + "\n3.3.3.3 \"GET /c\" 500\n");
		test.write("web-2.log", "4.4.4.4 \"GET /d\" 404\n");
		const std::string shown = "first lines of web-1.log, to fit the pattern to:\n1.1.1.1 \"GET /a\" 200\n"
			+ longLine.substr(0, 160) + "…\n";
		const programAnswer tallied = test.ft({"tally", "--pattern", R"("(\d{3}) )", "web-1.log", "web-2.log"});
		test.check("tally that finds no value shows the first file's first two non-blank lines, each clipped to 160 bytes",
			tallied.exit == 2 && tallied.output == "no values in 4 lines\n" + shown, tallied.all());
		const programAnswer filtered = test.ft({"tally", "--where", "POST", "web-1.log"});
		test.check("tally where that keeps no line shows the lines it read",
			filtered.exit == 2 && filtered.output == "no values in 0 of 3 lines (where /POST/)\n" + shown, filtered.output);
		const programAnswer rare = test.ft({"tally", "--min", "2", "web-2.log"});
		test.check("tally that found values, none often enough, shows no sample",
			rare.exit == 2 && rare.output == "no value seen 2 or more times among 1 value\n", rare.output);
		const programAnswer summed = test.ft({"stats", "--pattern", R"(took (\d+))", "web-1.log"});
		test.check("stats that finds no number shows the first lines",
			summed.exit == 2 && summed.output == "no numbers in 3 lines\n" + shown, summed.all());
		const programAnswer searched = test.ft({"grep", "POST", "web-1.log", "web-2.log"});
		test.check("grep that matches nothing shows the first file's first lines",
			searched.exit == 2 && searched.output == "no match for POST in 2 files\n" + shown, searched.all());
		const programAnswer recorded = test.ft({"--records", "grep", "POST", "web-1.log"});
		const Json record = recorded.json();
		test.check("grep's sample is shown, never data", record["noResult"] == Json(true) && record["data"] == Json("")
			&& record["sample"].size() == 3, recorded.output);
		test.write("empty.log", "\n\n");
		const programAnswer empty = test.ft({"grep", "POST", "empty.log"});
		test.check("grep of a file with no lines answers with the sentence alone",
			empty.exit == 2 && empty.output == "no match for POST in empty.log\n", empty.output);
	}

	const testGroup GROUP("unit", {{"where in tally", inTally}, {"where in grep", inGrep},
		{"first lines after no match", firstLines}});
}
