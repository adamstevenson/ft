// Lines a pattern gives up on, which are neither a match nor none, and lines too long to look at lightly.
#include "searchChecks.h"

#include <sys/resource.h>

namespace {
	constexpr long long LONG_LINE_BYTES = 20000000;

	// A pattern PCRE gives up on, with a line it can tell.
	const std::string HARD_LINE = text::repeat("a", 60) + "b\n";
	const std::string HARD_PATTERN = "^(a+)+$";

	void longLine(testCase& test) {
		test.write("long.txt", text::repeat("some words ", LONG_LINE_BYTES / 11) + "end\nlast end\n");
		test.answers("a long line is counted", test.ft({"grep", "-c", "end", "long.txt"}), 0, "2 matching lines");
		struct rusage used = {};
		::getrusage(RUSAGE_CHILDREN, &used);
		const long long peakBytes = used.ru_maxrss * 1024LL;
		test.check("a long line takes about its own size in memory", peakBytes < 4 * LONG_LINE_BYTES,
			std::to_string(peakBytes) + " bytes");
	}

	void givenUpOn(testCase& test) {
		test.write("hard.txt", HARD_LINE + "aaa\n" + HARD_LINE + "ccc\n");
		test.answers("lines given up on are said", test.ft({"grep", HARD_PATTERN, "hard.txt"}), 0,
			"note: 2 lines could not be checked");
		test.answers("lines given up on are no lines without a match", test.ft({"grep", "-v", HARD_PATTERN, "hard.txt"}), 0,
			"1 line without a match in hard.txt\n4:ccc");
		test.answers("a block where gave up on is told",
			test.ft({"grep", "--block", "--where", HARD_PATTERN, "ccc", "hard.txt"}), 2,
			"none of the 1 block around the matches of ccc in hard.txt is kept (where /^(a+)+$/); 1 block could not be checked");
	}

	void noMatchAlone(testCase& test) {
		test.write("hardest.txt", HARD_LINE);
		test.answers("no match is not said alone", test.ft({"grep", HARD_PATTERN, "hardest.txt"}), 2,
			"no match for ^(a+)+$ in hardest.txt; 1 line could not be checked");
		test.answers("nor for a tree", test.ft({"grep", "-r", "--include", "hardest.txt", HARD_PATTERN, "."}), 2,
			"1 line could not be checked");
		test.answers("nor by --block", test.ft({"grep", "--block", HARD_PATTERN, "hardest.txt"}), 2,
			"1 line could not be checked");
		test.answers("nor by --multiline", test.ft({"grep", "--multiline", HARD_PATTERN, "hardest.txt"}), 2,
			"1 file could not be checked");
	}

	void overThreads(testCase& test) {
		test.write("hardLarge.txt", text::repeat(text::repeat("an easy line\n", 9999) + HARD_LINE, 20));
		const Strings counting = {"grep", "-c", "-v", HARD_PATTERN, "hardLarge.txt"};
		test.answers("lines of every thread are counted", test.ft(counting), 0, "199980 lines without a match");
		test.answers("and those given up on", test.ft(counting), 0, "20 lines could not be checked");
	}

	void longLines(testCase& test) {
		test.write("accents.txt", text::repeat("un café noir ", 60000) + "\n");
		searchChecks::answersWithin(test, "a character class with an accent on a long line", 3,
			{"grep", "-c", "caf[é] x|noir $", "accents.txt"}, "1 matching line");
		test.write("over16.txt", "twice\n" + text::repeat(text::repeat("filler ", 20) + "\n", 125000) + "twice\n");
		test.answers("lines not checked for repeats are said", test.ft({"grep", "--limit", "1", "twice", "over16.txt"}), 0,
			"note: over16.txt: over 16MB, so not checked for repeated lines");
	}

	const testGroup GROUP("search", {{"the memory of a long line", longLine}, {"lines given up on", givenUpOn},
		{"no match beside lines given up on", noMatchAlone}, {"lines given up on by several threads", overThreads},
		{"long lines and long files", longLines}});
}
