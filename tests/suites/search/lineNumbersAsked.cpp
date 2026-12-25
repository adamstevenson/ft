// The line numbers ft show takes: from 1 on, and no way to count from the end but last.
#include "testCase.h"

namespace {
	void belowTheFirst(testCase& test) {
		test.write("lines.txt", "a\nb\nc\nd\n");
		test.write("large.log", text::repeat("a line of a log\n", 600000));
		for(const std::string file : {"lines.txt", "large.log"}) {
			test.answers("a start below 0 is refused", test.ft({"show", file, "-5"}), 1,
				"start is a line number from 1, not -5; last=5 reads the last 5 lines");
			test.answers("before an end that is none either", test.ft({"show", file, "-2", "-1"}), 1,
				"start is a line number from 1, not -2");
			test.answers("an end below 0 is refused", test.ft({"show", file, "2", "-1"}), 1,
				"end is a line number from 1, not -1");
			test.answers("so is a last of no lines", test.ft({"show", "--last", "-3", file}), 1,
				"last is a count of lines from 1, not -3");
		}
		test.answers("a start of 0 is the first line", test.ft({"show", "lines.txt", "0", "2"}), 0, "lines 1-2 of 4");
		test.answers("an end past the last line is the last", test.ft({"show", "lines.txt", "3", "99"}), 0, "lines 3-4 of 4");
	}

	const testGroup GROUP("search", {{"line numbers below 1", belowTheFirst}});
}
