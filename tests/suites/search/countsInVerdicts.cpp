// What the first line of a search says of its counts, and a flag that would change nothing.
#include "testCase.h"

namespace {
	const std::string BY_PATTERN = ", each pattern counted by itself";

	void severalPatterns(testCase& test) {
		test.write("a.txt", "foo\nbar\n\nfoo \nbaz\n");
		test.write("b.txt", "one\ntwo\nthree\n");
		test.answers("a line that two patterns match is counted for both, and the answer says so",
			test.ft({"grep", "--queries", "-c", "a.txt"}, {.input = "foo\noo\n"}), 0,
			"2 patterns: 1 of 1 file match, 4 matching lines" + BY_PATTERN + "\n");
		test.answers("as it does for the lines without a match",
			test.ft({"grep", "--queries", "-v", "a.txt", "b.txt"}, {.input = "foo\nbar\nzzz\n"}), 0,
			"3 patterns: 21 lines without a match in 2 of 2 files (a.txt 12, b.txt 9)" + BY_PATTERN + "\n");
		const programAnswer one = test.ft({"grep", "--queries", "a.txt"}, {.input = "foo\nnowhere\n"});
		test.answers("where one pattern alone matches, its count is that of the lines", one, 0,
			"2 patterns: 2 matching lines in a.txt\n");
		test.check("so nothing is said of it", !one.says(BY_PATTERN), one.all());
	}

	void withoutLines(testCase& test) {
		test.write("empty.txt", "");
		test.write("hollow.txt", "");
		test.write("full.txt", "x\n");
		test.answers("a file without lines has none without a match", test.ft({"grep", "-v", "x", "empty.txt"}), 2,
			"empty.txt is empty, so it has no line without a match for x");
		test.answers("nor do several", test.ft({"grep", "-v", "-c", "x", "empty.txt", "hollow.txt"}), 2,
			"2 files are empty, so they have no line without a match for x");
		test.answers("beside a file with lines the answer is about those",
			test.ft({"grep", "-v", "x", "empty.txt", "full.txt"}), 2, "every line of 2 files matches x");
	}

	void contextOverLines(testCase& test) {
		test.write("a.txt", "foo\nbar\nbaz\n");
		for(const std::string mode : {"multiline", "block"}) {
			test.answers("context does not go with " + mode, test.ft({"grep", "--" + mode, "-C", "2", "bar", "a.txt"}), 1,
				"context is for a search line by line, so it does not go with " + mode);
			test.answers("a context of 0 asks for none", test.ft({"grep", "--" + mode, "-C", "0", "bar", "a.txt"}), 0, "2:bar");
		}
	}

	const testGroup GROUP("search", {{"counts of several patterns", severalPatterns},
		{"lines without a match in an empty file", withoutLines}, {"context over lines", contextOverLines}});
}
