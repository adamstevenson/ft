// grep -o: each match with text is a row, and limit and offset count those rows.
#include "testCase.h"

namespace {
	void matchesWithoutText(testCase& test) {
		test.write("a.txt", "abafoo.barx1FOO\n");
		test.same("a match without text prints nothing", test.ft({"grep", "-o", "f*", "a.txt"}).lines(),
			Strings{"1 matching line in a.txt", "1:f"});
		test.write("mixed.txt", "none\n12 and 34\nnone\n5\n");
		test.same("nor is it counted for the page", test.ft({"grep", "-o", "--limit", "2", "\\d*", "mixed.txt"}).lines(),
			Strings{"4 matching lines in mixed.txt; showing the first 2 of the matches", "2:12", "2:34",
				"note: capped at 2 matches; offset=2 shows the next page"});
		test.write("pairs.txt", "a= b=1\n");
		test.same("an empty group of a match with text is shown", test.ft({"grep", "-o", "\\w=(\\d*)", "pairs.txt"}).lines(),
			Strings{"1 matching line in pairs.txt", "1:", "1:1"});
	}

	void severalOnALine(testCase& test) {
		test.write("min.json", text::repeat("{\"id\":7},", 5000) + "\n");
		test.same("limit holds within a line", test.ft({"grep", "-o", "--limit", "2", "\"id\":\\d", "min.json"}).lines(),
			Strings{"1 matching line in min.json; showing the first 2 of the matches", "1:\"id\":7", "1:\"id\":7",
				"note: capped at 2 matches; offset=2 shows the next page"});
		const Strings standing = test.ft({"grep", "-o", "\"id\":\\d", "min.json"}).lines();
		test.same("and so does the limit of 100 when none is given", static_cast<long long>(standing.size()), 102);
		test.write("ids.txt", "1 2 3\n4 5\n6\n");
		test.same("offset skips matches, not lines",
			test.ft({"grep", "-o", "--offset", "2", "--limit", "3", "\\d", "ids.txt"}).lines(),
			Strings{"3 matching lines in ids.txt; showing 3-5 of the matches", "1:3", "2:4", "2:5",
				"note: capped at 3 matches; offset=5 shows the next page"});
		test.same("a page that takes them all says nothing of it",
			test.ft({"grep", "-o", "--limit", "6", "\\d", "ids.txt"}).lines(),
			Strings{"3 matching lines in ids.txt", "1:1", "1:2", "1:3", "2:4", "2:5", "3:6"});
	}

	const testGroup GROUP("search", {{"only_matching without text", matchesWithoutText},
		{"only_matching on pages", severalOnALine}});
}
