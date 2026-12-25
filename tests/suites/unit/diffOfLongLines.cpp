// The part of a long line that ft diff shows, and the line endings it names.
#include "testCase.h"

namespace {
	void changeFarAlong(testCase& test) {
		const std::string start = text::repeat("x", 400);
		test.write("one.txt", "one\n" + start + "OLD\n");
		const programAnswer replaced = test.ft({"diff", "--stdin", "one.txt"}, {.input = "one\n" + start + "NEW\n"});
		test.answers("the line taken out is shown where it differs", replaced, 0, "xOLD\n");
		test.answers("and the one put in", replaced, 0, "xNEW\n");
		test.check("both from a little before that", replaced.says("\n-…xxx") && replaced.says("\n+…xxx")
			&& !replaced.says(text::repeat("x", 100)), replaced.output);
		const programAnswer recorded = test.ft({"--records", "diff", "--stdin", "one.txt"},
			{.input = "one\n" + start + "NEW\n"});
		test.check("a pipe step still gets the whole lines",
			text::contains(recorded.json()["data"].text(), "-" + start + "OLD\n+" + start + "NEW\n"), recorded.output);
	}

	void changeInCharacters(testCase& test) {
		const std::string start = text::repeat("é", 300);
		test.write("one.txt", start + "1\n");
		const programAnswer answer = test.ft({"diff", "--stdin", "one.txt"}, {.input = start + "2"});
		test.check("the cut keeps characters whole, and a missing final newline parts no pair",
			answer.says("\n-…é") && answer.says("\n+…é") && answer.says("é2\n"), answer.output);
	}

	void linesWithoutPair(testCase& test) {
		const std::string start = text::repeat("x", 400);
		test.write("one.txt", start + "OLD\nlast\n");
		const programAnswer answer = test.ft({"diff", "--stdin", "one.txt"}, {.input = "last\n"});
		test.answers("a line only taken out is shown from its start", answer, 0,
			"\n-" + text::repeat("x", 299) + "…\n");
	}

	void noLineBreaks(testCase& test) {
		test.write("one.txt", "a");
		const programAnswer single = test.ft({"diff", "--stdin", "one.txt"}, {.input = "a\r\n"});
		test.answers("a file without a line break lacks the final one", single, 0, "final newline: one.txt has none");
		test.check("and has no line endings that differ", !single.says("line endings") && !single.says("CRLF"),
			single.output);
	}

	const testGroup GROUP("unit", {{"diff of lines that differ far along", changeFarAlong},
		{"diff of long lines in UTF-8", changeInCharacters}, {"diff of long lines without a pair", linesWithoutPair},
		{"diff of a file without line breaks", noLineBreaks}});
}
