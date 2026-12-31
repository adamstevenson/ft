// The rows of a search: which are marked as standing more than once, what each of several patterns shows of its own, and
// what is said of a row that is not there.
#include "mcpClient.h"
#include "searchChecks.h"

namespace {
	const std::string BY_LINES = "lines are searched one by one, so ";
	const std::string OVER_LINES = " matches; multiline=true matches over lines";

	void givenUpOnLater(testCase& test) {
		const std::string hard = "x" + text::repeat("a", 60) + "b\n";
		const std::string pattern = "x|(?:a+)+$";
		test.write("hard.txt", hard + "x\n");
		const programAnswer found = test.ft({"grep", "-o", pattern, "hard.txt"});
		test.answers("a line given up on after its first match is said", found, 0, "note: 1 line could not be checked");
		test.check("beside the matches of the others", found.says("\n2:x\n"), found.all());
		test.write("hardLarge.txt", text::repeat("an easy line\n", 200000) + hard);
		test.answers("also of a file read in stretches", test.ft({"grep", "-o", pattern, "hardLarge.txt"}), 0,
			"note: 1 line could not be checked");
	}

	void insideOtherLines(testCase& test) {
		test.write("ends.js", "a = {\n\tb: {\n\t};\n};\nif(a) { b(); };\nx\n");
		test.same("a row that stands inside other lines is no anchor", test.ft({"grep", "^\\};", "ends.js"}).rows(),
			"4:};  [3x pin @4]\n");
		test.answers("an edit refuses it too", test.ft({"batch", "ends.js"},
			{.input = "@@ft-row-edit-01@@ replace\n};\n@@ft-row-edit-01@@ with\n}\n"}), 2, "anchor matches 3 sites");
		test.write("nested.txt", "a\naa\naaa\nb aa\nxyz\nyz\n");
		test.same("every row has its own count, also of places that overlap", test.ft({"grep", "", "nested.txt"}).rows(),
			"1:a  [8x pin @1]\n2:aa  [4x pin @2]\n3:aaa\n4:b aa\n5:xyz\n6:yz  [2x pin @6]\n");
		test.write("spaces.txt", "one \none two\nthree\n");
		test.same("spaces at the end of a row part it from none", test.ft({"grep", "^one $|three", "spaces.txt"}).rows(),
			"1:one   [2x pin @1]\n3:three\n");
		const std::string wide = text::repeat("wide ", 20000) + "end";
		test.write("wide.txt", wide + "\nbefore " + wide + "\n");
		const std::string row = test.ft({"grep", "--clip", "0", "^wide", "wide.txt"}).rows();
		test.check("a very long row is looked for too", row.ends_with("end  [2x pin @1]\n"), text::part(row, -60));
	}

	void repeatsInTime(testCase& test) {
		std::string lines;
		for(int number = 0; number < 200000; number++) lines += "\tentry(" + std::to_string(number) + ", \"some words\");\n";
		test.write("entries.js", lines + "x entry(7, \"some words\");\n");
		searchChecks::answersWithin(test, "all rows of a long file are counted in one go", 6,
			{"grep", "--limit", "200000", "^\\tentry\\(", "entries.js"}, "\n200000:\tentry(199999, \"some words\");\n");
	}

	void blankRows(testCase& test) {
		test.write("blank.txt", "a\n\nb\n  \n\n");
		test.same("a blank row has no pin", test.ft({"grep", "^\\s*$", "blank.txt"}).rows(), "2:\n4:  \n5:\n");
	}

	void repeatsInContext(testCase& test) {
		test.write("twice.txt", "one\nx;\ntwo\nthree\nfour\n\tx;\nsix\n");
		test.same("rows in context are marked", test.ft({"grep", "-C", "1", "x;", "twice.txt"}).rows(),
			"1-one\n2:x;  [2x pin @2]\n3-two\n--\n5-four\n6:\tx;\n7-six\n");
		test.same("unless plain rows are asked for", test.ft({"grep", "--no-tag", "-C", "1", "^x;", "twice.txt"}).rows(),
			"1-one\n2:x;\n3-two\n");
	}

	void nothingPasses(testCase& test) {
		test.write("a.txt", "one\ntwo\n");
		test.write("b.txt", "three\n");
		test.answers("a filter that keeps no line is named", test.ft({"grep", "-v", "--where", "ERROR", "one", "a.txt"}), 2,
			"no line of a.txt passes (where /ERROR/)\n");
		test.answers("also of several files", test.ft({"grep", "-v", "--where-not", "e|o", "zzz", "a.txt", "b.txt"}), 2,
			"no line of 2 files passes (where not /e|o/)\n");
		test.answers("one that keeps lines which all match is told as before",
			test.ft({"grep", "-v", "--where", "one", "o", "a.txt"}), 2, "every line of a.txt (where /one/) matches o");
		test.write("large.txt", text::repeat("a line of words\n", 200000));
		test.answers("and so for a file read in stretches",
			test.ft({"grep", "-v", "--where", "ERROR", "words", "large.txt"}), 2, "no line of large.txt passes (where /ERROR/)");
		test.answers("whose lines all match", test.ft({"grep", "-v", "--where", "line", "words", "large.txt"}), 2,
			"every line of large.txt (where /line/) matches words");
	}

	void patternsOnAPage(testCase& test) {
		test.write("a.txt", "one 1\none 2\ntwo\n");
		const std::string patterns = "one\ngone\ntwo\nlost\n";
		test.same("patterns past the page have their counts, and those without a match are named",
			test.ft({"grep", "--queries", "--limit", "1", "a.txt"}, {.input = patterns}).rows(),
			"# one (2 matching lines)\n1:one 1\n# two (1 matching line)\nno match for gone, lost\n"
			"note: capped at 1 matches; offset=1 shows the next page\n");
		test.same("so have those before it",
			test.ft({"grep", "--queries", "--offset", "2", "a.txt"}, {.input = patterns}).rows(),
			"# one (2 matching lines)\n# two (1 matching line)\n3:two\nno match for gone, lost\n");
		test.same("with context too",
			test.ft({"grep", "--queries", "-C", "1", "--limit", "1", "a.txt"}, {.input = patterns}).rows(),
			"# one (2 matching lines)\n1:one 1\n2:one 2\n# two (1 matching line)\nno match for gone, lost\n"
			"note: capped at 1 matches; offset=1 shows the next page\n");
		test.same("lines without a match that all fit have the labels they had",
			test.ft({"grep", "--queries", "-v", "--limit", "1", "a.txt"}, {.input = "one\none|two\n"}).rows(),
			"# one\n3:two\n# one|two\n");
		test.same("on a page that is cut they are counted as such", test.ft({"grep", "--queries", "-v", "--limit", "1", "a.txt"},
			{.input = "two\none|two\n"}).rows(), "# two (2 lines without a match)\n1:one 1\n"
			"no line without a match for one|two\nnote: capped at 1 matches; offset=1 shows the next page\n");
		test.same("a page that takes all is as it was",
			test.ft({"grep", "--queries", "a.txt"}, {.input = patterns}).rows(),
			"# one\n1:one 1\n2:one 2\n# gone\n# two\n3:two\n# lost\n");
	}

	void brokenPatterns(testCase& test) {
		test.write("a.txt", "one\ntwo\nthree\n");
		for(const std::string pattern : {"one\\ntwo", "\\w+\\s*\\n\\s+a longer text", "one\ntwo", "one\\x0Atwo", "two\\n+"}) {
			for(const std::string mode : {"--tag", "--block"}) {
				test.answers("a line break is explained: " + pattern + " " + mode, test.ft({"grep", mode, pattern, "a.txt"}), 2,
					"; " + BY_LINES + "it never" + OVER_LINES);
			}
		}
		test.answers("a fixed one too", test.ft({"grep", "-F", "one\ntwo", "a.txt"}), 2, BY_LINES + "it never" + OVER_LINES);
		for(const Strings& mode : {Strings{"grep", "--queries"}, Strings{"grep", "--queries", "--block"}}) {
			test.answers("one of several is named", test.ft(searchChecks::joined({mode, {"a.txt"}}),
				{.input = "three\none\\ntwo\n"}), 0, "note: " + BY_LINES + "one\\ntwo never" + OVER_LINES);
		}
		for(const std::string pattern : {"gone\\n?", "gone\\n*", "gone[^\\n]", "gone[]\\n]", "gone|one\\ntwo", "gone\\\\n",
				"gone(\\n|$)"}) {
			const programAnswer other = test.ft({"grep", pattern, "a.txt"});
			test.check("a pattern that may match without one is not: " + pattern, other.exit == 2 && !other.says(BY_LINES),
				other.all());
		}
		const programAnswer literal = test.ft({"grep", "-F", "gone\\n", "a.txt"});
		test.check("nor is a fixed backslash", literal.exit == 2 && !literal.says(BY_LINES), literal.all());
	}

	void onlyMatchingInContext(testCase& test) {
		test.write("a.txt", "one\ntwo\nthree\n");
		const std::string words = "note: only_matching was not used: with context the whole lines are shown";
		const programAnswer both = test.ft({"grep", "-o", "-C", "1", "tw", "a.txt"});
		test.answers("only_matching with context is said to do nothing", both, 0, words);
		test.check("and whole lines are shown", both.says("\n1-one\n2:two\n3-three\n"), both.all());
		const programAnswer alone = test.ft({"grep", "-o", "-C", "0", "tw", "a.txt"});
		test.check("a context of 0 leaves it", alone.says("\n2:tw\n") && !alone.says("not used"), alone.all());
	}

	void lineNumbersAsked(testCase& test) {
		test.write("a.txt", "one\ntwo\n");
		const Json files = Json::list({test.pathOf("a.txt")});
		const mcpClient::reply found = mcpClient::callAlone("ft_grep",
			Json::object({{"pattern", "two"}, {"files", files}, {"line_numbers", true}}));
		test.check("ft_grep takes line_numbers=true", !found.isError && found.says("\n2:two")
			&& found.says("note: dropped line_numbers=true: ft_grep always prints line numbers"), found.text);
	}

	const testGroup GROUP("search", {{"a line given up on after a match", givenUpOnLater},
		{"rows inside other lines", insideOtherLines}, {"many rows in a long file", repeatsInTime},
		{"blank rows", blankRows}, {"repeated rows in context", repeatsInContext},
		{"a filter that keeps no line", nothingPasses}, {"several patterns on a page", patternsOnAPage},
		{"patterns with a line break", brokenPatterns}, {"only_matching in context", onlyMatchingInContext},
		{"line_numbers for ft_grep", lineNumbersAsked}});
}
