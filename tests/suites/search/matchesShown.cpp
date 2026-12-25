// How the matches of a search are laid out: pages, context, the names of files, spanning matches and clipped lines.
#include "searchChecks.h"
#include "testArchives.h"

using searchChecks::joined;

namespace {
	void writePair(testCase& test) {
		test.write("pair/a.txt", "alpha\nbeta\ngamma\n");
		test.write("pair/b.txt", "alpha\n");
	}

	void contextOnPages(testCase& test) {
		test.write("app.txt", searchChecks::errorLog());
		test.same("context stops at the limit", test.ft({"grep", "-C", "1", "--limit", "2", "ERROR", "app.txt"}).lines(),
			Strings{"20 matching lines in app.txt; showing the first 2", "3-line 3", "4:ERROR 3", "5-line 4", "--", "7-line 6",
				"8:ERROR 6", "9-line 7", "note: capped at 2 matches; offset=2 shows the next page"});
		test.same("and starts at the offset",
			test.ft({"grep", "-C", "4", "--limit", "1", "--offset", "19", "ERROR", "app.txt"}).lines(),
			Strings{"20 matching lines in app.txt; showing 20-20", "76:ERROR 57", "77-line 58", "78-line 59", "79-line 60",
				"80:ERROR 60"});
		test.answers("an offset past the last match", test.ft({"grep", "--offset", "90", "ERROR", "app.txt"}), 0,
			"20 matching lines in app.txt; none past offset 90");
	}

	// The rows of a search over one file leave its name to the verdict; over several, each row names its own.
	void namesOnRows(testCase& test) {
		writePair(test);
		test.same("one file: rows start with the line number", test.ft({"grep", "-o", "[a-z]eta", "pair/a.txt"}).lines(),
			Strings{"1 matching line in pair/a.txt", "2:beta"});
		test.same("one file: so do spanning matches", test.ft({"grep", "--multiline", "beta\\ngam", "pair/a.txt"}).lines(),
			Strings{"1 match in pair/a.txt, each shown over the lines it spans", "2:beta", "3-gamma"});
		test.same("several files: every row names its file, though one alone matches",
			test.ft({"grep", "-C", "1", "beta", "pair/a.txt", "pair/b.txt"}).lines(),
			Strings{"1 matching line in 1 of 2 files", "pair/a.txt-1-alpha", "pair/a.txt:2:beta", "pair/a.txt-3-gamma"});
		test.same("several files: and so do spanning matches",
			test.ft({"grep", "--multiline", "beta\\ngam", "pair/a.txt", "pair/b.txt"}).lines(),
			Strings{"1 match in 1 file, each shown over the lines it spans", "pair/a.txt:2:beta", "pair/a.txt-3-gamma"});
	}

	// A group that took nothing on any line only holds an alternation together, so it is not tallied and cuts no page.
	void talliedGroups(testCase& test) {
		test.write("headings.txt", text::repeat("# one\n", 60));
		Strings rows = {"60 matching lines in headings.txt"};
		for(int number = 1; number <= 60; number++) rows.push_back(std::to_string(number) + ":# one");
		test.same("a group that took nothing is not tallied",
			test.ft({"grep", "--no-tag", R"(^#|^\s*(//|\*))", "headings.txt"}).lines(), rows);
		test.write("mixed.txt", text::repeat("# one\n", 59) + "// two\n");
		test.answers("one that took something once is", test.ft({"grep", R"(^#|^\s*(//|\*))", "mixed.txt"}), 0,
			"group 1 over 60 matching lines: (empty) ×59, // ×1");
	}

	void namesInListings(testCase& test) {
		test.write("large/app.log", "ERROR now\n");
		test.same("a folder given with a slash is shown with one",
			test.ft({"grep", "-r", "-l", "ERROR now", "large/"}).lines(),
			test.ft({"grep", "-r", "-l", "ERROR now", "large"}).lines());
		test.write("broken/two\nlines.txt", "a\n");
		test.answers("a line break in a name keeps its row whole", test.ft({"ls", "broken"}), 0, "broken/two\\nlines.txt");
		test.answers("for find too", test.ft({"find", "broken"}), 0, "broken/two\\nlines.txt");
		for(int number = 0; number < 60; number++) {
			test.write("cache/a/" + std::to_string(number), "");
			test.write("cache/b/" + std::to_string(number), "");
		}
		test.answers("folded folders of one parent share a note", test.ft({"find", "--type", "f", "cache"}), 0,
			"note: in cache/, one row each: a/ (60 files, largest 0 bytes), b/ (60 files, largest 0 bytes); "
			"paths=[\"cache/a\"] lists one");
	}

	void refusedParameters(testCase& test) {
		test.write("app.txt", searchChecks::errorLog());
		const std::vector<std::pair<std::string, Strings>> parameters = {{"invert", Strings{"-v"}}, {"count", Strings{"-c"}},
			{"files_only", Strings{"-l"}}, {"only_matching", Strings{"-o"}}, {"offset", Strings{"--offset", "2"}}};
		for(const std::string& mode : Strings{"multiline", "block"}) {
			for(const auto& [parameter, flags] : parameters) {
				test.answers(parameter + " does not go with " + mode,
					test.ft(joined({Strings{"grep", "--" + mode}, flags, Strings{"a", "app.txt"}})), 1,
					parameter + " is for a search line by line, so it does not go with " + mode);
			}
		}
	}

	void severalLinesAMatch(testCase& test) {
		writePair(test);
		test.write("bundle.js", text::repeat("a=1;", 5000) + "sought()" + text::repeat("b=2;", 5000) + "\n");
		test.write("plain.log.gz", testArchives::gzip("one\ntwo\n"));
		for(const std::string& name : Strings{"multiline", "block"}) {
			const std::string mode = "--" + name;
			const programAnswer clipped = test.ft({"grep", mode, "sought", "bundle.js"});
			test.check(name + " clips a long line", clipped.all().size() < 700, clipped.all());
			test.answers("and says so", clipped, 0, "  [clipped 39KB]");
			const programAnswer whole = test.ft({"grep", mode, "--clip", "0", "sought", "bundle.js"});
			test.check("unless whole lines are asked for", whole.all().size() > 40000, whole.all());
			test.answers(name + " says how a file was read", test.ft({"grep", mode, "two", "plain.log.gz"}), 0,
				"(1 gzip-compressed file read decompressed)");
			test.answers("and what exclude matched", test.ft({"grep", mode, "--exclude", "nothing", "two", "plain.log.gz"}), 0,
				"exclude nothing matched nothing");
			const programAnswer limited = test.ft({"grep", mode, "--limit", "1", "beta", "pair/a.txt", "pair/b.txt"});
			test.check(name + " stops at the limit only when more is there", !text::contains(limited.all(), "stopped"),
				limited.all());
		}
	}

	void emptyMatches(testCase& test) {
		test.write("blankLine.txt", "one\n\nthree\n");
		test.same("an empty match shows its line", test.ft({"grep", "--multiline", "^$", "blankLine.txt"}).lines(),
			Strings{"1 match in blankLine.txt, each shown over the lines it spans", "2:"});
		test.same("once, and not beside a match with text", test.ft({"grep", "--multiline", "h*", "blankLine.txt"}).lines(),
			Strings{"3 matches in blankLine.txt, each shown over the lines it spans", "1:one", "2:", "3:three"});
		test.same("a match past the limit is said",
			test.ft({"grep", "--multiline", "--limit", "1", "e$", "blankLine.txt"}).lines(),
			Strings{"1 match in blankLine.txt, each shown over the lines it spans", "1:one",
				"note: stopped at limit 1; raise limit to see more"});
	}

	void columnsAndTimes(testCase& test) {
		test.write("states.csv", "id,name,status\n1,open,open\n2,open,closed\n3,open,closed\n4,x,open\n");
		test.answers("nor among the cells of a column", test.ft({"grep", "--where", "^1", "open", "states.csv"}), 0,
			"the matches fall in columns name (1), status (1);");
		test.write("zones.log", "x 2026-12-01T03:00:00Z err\r\ny 2026-12-01T03:00:00+02:00 err\r\n");
		test.same("nor among the times", test.ft({"grep", "--where", "^x.*err$", "err", "zones.log"}).lines()[0],
			"1 matching line in zones.log (where /^x.*err$/)");
		test.write("rows.csv", "id,state,note\n1,open,a\n2,closed,b\n");
		test.answers("no one of several patterns is proposed for a column",
			test.ft({"grep", "--queries", "rows.csv"}, {.input = "nowhere\nopen\n"}), 0, "where=\"state~<pattern>\"");
	}

	const testGroup GROUP("search", {{"context on a page", contextOnPages}, {"the names on rows", namesOnRows},
		{"groups that are tallied", talliedGroups}, {"names in listings", namesInListings},
		{"parameters for a search line by line", refusedParameters}, {"matches of several lines", severalLinesAMatch},
		{"empty matches", emptyMatches}, {"lines that where leaves out", columnsAndTimes}});
}
