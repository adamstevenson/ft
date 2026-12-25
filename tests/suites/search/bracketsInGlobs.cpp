// What an answer says of files that a glob with brackets passed over, and the glob it offers for them.
#include "testCase.h"

namespace {
	void setsInAnyCase(testCase& test) {
		test.write("letters/a.txt", "needle\n");
		test.write("letters/B.TXT", "needle\n");
		const programOptions there{.folder = test.pathOf("letters")};
		test.answers("a range is offered in both cases", test.ft({"grep", "needle", "[A-B].*"}, there), 0,
			"1 more file matches [A-B].* if case is ignored: a.txt; files=[\"[A-Ba-b].*\"] selects them");
		test.answers("which takes the file", test.ft({"grep", "-l", "needle", "[A-Ba-b].*"}, there), 0, "2 of 2 files match");
		test.answers("so is one of an include", test.ft({"ls", "--include", "[A-B].*", "."}, there), 0,
			"include=\"[A-Ba-b].*\" selects them");
		test.answers("and each letter of a set", test.ft({"ls", "[ab1-].txt"}, there), 0,
			"files=[\"[aAbB1-].[tT][xX][tT]\"] selects them");
		test.answers("a set that already holds both is kept", test.ft({"ls", "[aAb].txt"}, there), 0,
			"files=[\"[aAbB].[tT][xX][tT]\"] selects them");
		const programAnswer negated = test.ft({"ls", "[!a-z].*"}, {.folder = test.pathOf("letters")});
		test.check("a set of all but some takes what it says", negated.says("B.TXT") && !negated.says("case is ignored"),
			negated.all());
	}

	void withoutAnOffer(testCase& test) {
		test.write("escaped/a.txt", "needle\n");
		test.write("escaped/B.TXT", "needle\n");
		const programAnswer named = test.ft({"ls", "*.\\txt"}, {.folder = test.pathOf("escaped")});
		test.check("a glob that would not take the files is not offered",
			named.says("if case is ignored: B.TXT") && !named.says("selects them"), named.all());
	}

	void bracketsOfAName(testCase& test) {
		test.write("copies/b[1].txt", "needle\n");
		test.write("copies/b1.txt", "needle\n");
		const programOptions there{.folder = test.pathOf("copies")};
		const programAnswer listed = test.ft({"ls", "b[1]*"}, there);
		test.answers("a file passed over because the brackets were read as part of a name is said to be so", listed, 0,
			"1 more file matches b[1]* if its brackets are read as a set of characters: b1.txt; "
			"files=[\"[bB][1]*\"] selects them");
		test.check("and not to differ in case", !listed.says("case is ignored"), listed.all());
		test.answers("the glob offered takes it", test.ft({"ls", "[bB][1]*"}, there), 0, "b1.txt");
		test.write("copies/B1.TXT", "needle\n");
		test.answers("both reasons are given, each for its files", test.ft({"ls", "b[1]*"}, there), 0,
			"1 more file matches b[1]* if case is ignored: B1.TXT; 1 more file matches b[1]* if its brackets");
		test.write("copies/[1].txt", "needle\n");
		test.write("copies/1.txt", "needle\n");
		const programAnswer digits = test.ft({"ls", "[1]*"}, there);
		test.check("the same glob is not offered again",
			digits.says("as a set of characters: 1.txt") && !digits.says("selects them"), digits.all());
	}

	const testGroup GROUP("search", {{"sets of characters in any case", setsInAnyCase},
		{"globs that cannot be offered", withoutAnOffer}, {"brackets in file names", bracketsOfAName}});
}
