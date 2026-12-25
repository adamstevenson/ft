// The numbers stats takes from a line or from a list given directly, and the lines tally counts as one value.
#include "testCase.h"

namespace {
	programAnswer statsOf(const testCase& test, const std::string& input) {
		return test.ft({"stats", "--numbers", "--stats", "count,sum"}, {.input = input});
	}

	void checkTotal(testCase& test, const std::string& input, int count, const std::string& sum) {
		const programAnswer answer = statsOf(test, input);
		test.check("the numbers of '" + input + "'", answer.exit == 0
			&& answer.says("\ncount   " + std::to_string(count) + "\nsum     " + sum + "\n"), answer.all());
	}

	void listsOfNumbers(testCase& test) {
		checkTotal(test, "1,2,3", 3, "6");
		checkTotal(test, "10,20,30", 3, "60");
		checkTotal(test, "10 20 30\n", 3, "60");
		checkTotal(test, "10, 20, 30", 3, "60");
		checkTotal(test, "100,200,3", 3, "303");
		checkTotal(test, "-1.5, 2k", 2, "1998.5");
		checkTotal(test, "10\n20\n30\n", 3, "60");
		checkTotal(test, "1,234", 1, "1234");
		checkTotal(test, "10 ms", 1, "10");
		checkTotal(test, "2k", 1, "2000");
		const programAnswer pattern = test.ft({"stats", "--numbers", "--pattern", "^(\\d+)"}, {.input = "10,20"});
		test.answers("a pattern is matched with the line as it is", pattern, 0, "1 number from 1 line");
	}

	void numbersLeftOut(testCase& test) {
		const std::string note = " more numbers than the first, which alone was taken";
		test.answers("columns give their first number, and that is said", statsOf(test, "1 10\n2 20\n"), 0,
			"note: 2 lines hold" + note);
		test.answers("and so for one among words", statsOf(test, "10 ms 20 ms"), 0, "note: 1 line holds" + note);
		const programAnswer named = statsOf(test, "4\t./a2\n8\t./b\n");
		test.check("a digit in a name is no number", named.exit == 0 && !named.says("note:"), named.all());
	}

	void suffixesBeforeText(testCase& test) {
		const programAnswer sizes = statsOf(test, "2k\n2k rows\n1.5M\t/var\n");
		test.check("2k is 2000 whatever follows it",
			sizes.says("sum     1504000") && sizes.says("3 values written with a k or M"), sizes.all());
		const programAnswer units = statsOf(test, "2G\t/x\n3K\t/y\n5 ms\n");
		test.answers("a unit that is not applied is named", units, 0,
			"note: 1 number is directly followed by a unit of size, which was left out (2G read as 2)");
		test.check("only the others are added up", units.says("sum     3007"), units.all());
		test.answers("each of them is counted", statsOf(test, "10MB\n4KiB\n7Kb/s\n12e4567\n3 MB\n"), 0,
			"note: 2 numbers are directly followed by a unit of size, which was left out (10MB read as 10)");
		const programAnswer plain = statsOf(test, "shard-12 up\n5Main\n12e4567\n");
		test.check("other letters are no unit", plain.says("sum     29") && !plain.says("unit"), plain.all());
	}

	void linesInBlanks(testCase& test) {
		test.write("indent.txt", "a\n  a\n\ta\nb\n\nb \n  c\n  c\n");
		const programAnswer merged = test.ft({"tally", "indent.txt"});
		test.answers("lines that differ in the blanks around them count as one, and that is said", merged, 0,
			"note: 3 lines differ from others only in the blanks around them, which were left out\n");
		test.check("three values are left", merged.says("7 values from 7 lines, 3 distinct\n"), merged.all());
		test.write("even.txt", "  a\n  a\n    b\n");
		const programAnswer even = test.ft({"tally", "even.txt"});
		test.check("nothing is said where no two lines differ so", even.exit == 0 && !even.says("note:"), even.all());
		test.write("cases.txt", "A\n a\n");
		test.answers("letter case set aside, they may", test.ft({"tally", "-i", "cases.txt"}), 0,
			"note: 1 line differs from");
	}

	void largeWholeNumbers(testCase& test) {
		test.write("ids.txt", "9007199254740993\n9007199254740992\n9007199254740994\n-9007199254740992\n"
			"-9007199254740993\n9007199254740992.0\n5\n");
		const std::string ordered = "      1  -9007199254740993\n      1  -9007199254740992\n      1  5\n"
			"      1  9007199254740992\n      1  9007199254740993\n      1  9007199254740992.0\n"
			"      1  9007199254740994\n";
		test.answers("sort=value puts numbers past 2^53 in order", test.ft({"tally", "--sort", "value", "ids.txt"}), 0,
			ordered);
		test.answers("and so do ties under sort=count", test.ft({"tally", "ids.txt"}), 0, ordered);
	}

	const testGroup GROUP("data", {{"stats of a list given directly", listsOfNumbers},
		{"stats of lines with several numbers", numbersLeftOut}, {"stats of numbers with a suffix", suffixesBeforeText},
		{"tally of lines in blanks", linesInBlanks}, {"tally of large whole numbers", largeWholeNumbers}});
}
