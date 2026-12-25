// Numbers of more digits than a double holds, in the answers of table, json and stats.
#include "testCase.h"

namespace {
	const std::string LONG_IDS = "id\n1234567890123456788\n1234567890123456789\n-1234567890123456788\n"
		"-1234567890123456789\n12345678901234567890\n12345678901234567891\n";

	void conditionsOnTables(testCase& test) {
		test.write("ids.csv", LONG_IDS);
		const std::vector<std::pair<std::string, int>> kept = {{"id>1234567890123456788", 3},
			{"id>=1234567890123456789", 3}, {"id<1234567890123456789", 3}, {"id<=1234567890123456788", 3},
			{"id<-1234567890123456788", 1}, {"id>-1234567890123456789", 5}, {"id>12345678901234567890", 1},
			{"id>=1,234,567,890,123,456,789", 3}, {"id>1.234567890123456788e18", 3}};
		for(const auto& [condition, count] : kept) {
			test.answers("the rows where " + condition, test.ft({"table", "--where", "ids.csv"}, {.input = condition}), 0,
				std::to_string(count) + " of 6 rows match");
		}
		test.write("sizes.csv", "size\n9007199254740993\n9007199254740992\n2k\n1.50\n");
		test.answers("just past the numbers a double holds",
			test.ft({"table", "--where", "sizes.csv"}, {.input = "size>9007199254740992"}), 0, "1 of 4 rows match");
		test.answers("a number written otherwise is no larger",
			test.ft({"table", "--where", "sizes.csv"}, {.input = "size>=2,000 && size<=2000.0"}), 0, "1 of 4 rows match");
		test.answers("nor one with a zero at its end",
			test.ft({"table", "--where", "sizes.csv"}, {.input = "size>1.5 && size<=2000"}), 0, "1 of 4 rows match");
	}

	void conditionsElsewhere(testCase& test) {
		const programAnswer found = test.ft({"json", "--stdin", "--where", "id>1234567890123456788"},
			{.input = R"([{"id":1234567890123456788},{"id":1234567890123456789}])"});
		test.answers("json tells neighboring ids apart", found, 0, "[*]: 1 of 2 values has");
		test.check("and keeps the larger", found.says("[1] = {\"id\":1234567890123456789}"), found.all());
		test.write("ids.csv", LONG_IDS);
		test.answers("so does stats",
			test.ft({"stats", "--field", "id", "--where", "id>12345678901234567890", "ids.csv"}), 0, "1 value of id");
	}

	void totalsOfColumns(testCase& test) {
		test.write("big.csv", "huge,mix\n18446744073709551615,9223372036854775807\n1,1\n1,-1\n");
		test.answers("a sum past 64 bits", test.ft({"table", "--sum", "huge", "big.csv"}), 0, ": 18446744073709551617\n");
		test.answers("a sum that is past 64 bits on its way only", test.ft({"table", "--sum", "mix", "big.csv"}), 0,
			": 9223372036854775807\n");
		test.answers("the range of numbers past 64 bits", test.ft({"table", "--columns", "huge", "big.csv"}), 0,
			"min 1, max 18446744073709551615, ");
		test.write("signs.csv", "n\n-100000000000000000000000000000000001\n5\n1000000000000000000\n-000\n");
		test.answers("the range of numbers with either sign", test.ft({"table", "--limit", "0", "signs.csv"}), 0,
			"min -100000000000000000000000000000000001, max 1000000000000000000, ");
		test.answers("a sum of 36 digits", test.ft({"table", "--sum", "n", "signs.csv"}), 0,
			": -99999999999999998999999999999999996\n");
	}

	void totalsWithFewerDigits(testCase& test) {
		const std::string longest = "1" + std::string(40, '0') + "1";
		test.write("long.csv", "group,n\na," + longest + "\na,1\n");
		const std::string note = "n: 1 cell holds a whole number of more digits than are worked with here (" + longest;
		test.answers("a sum that is not to the last digit says so", test.ft({"table", "--sum", "n", "long.csv"}), 0, note);
		test.answers("so do those of groups", test.ft({"table", "--by", "group", "--sum", "n", "long.csv"}), 0, note);
		test.answers("so does a profile", test.ft({"table", "long.csv"}), 0, note);
		test.write("exact.csv", "n\n9007199254740993\n");
		const programAnswer exact = test.ft({"table", "--sum", "n", "exact.csv"});
		test.check("and one that is does not", !exact.says("note:"), exact.all());
	}

	void decimalsOfTotals(testCase& test) {
		test.write("rates.csv", "rate\n1.234\n1.111\n0.0349\n");
		test.answers("a profile rounds the mean alone", test.ft({"table", "rates.csv"}), 0,
			"min 0.0349, max 1.234, mean 0.79, sum 2.3799");
		test.answers("a sum keeps the decimals of the cells", test.ft({"table", "--sum", "rate", "rates.csv"}), 0,
			"sum of rate over 3 rows: 2.3799");
		test.write("zeros.csv", "change\n-0.00\n0.00\n");
		test.answers("zero has no sign", test.ft({"table", "zeros.csv"}), 0, "min 0, max 0, mean 0, sum 0");
	}

	void rangesInJson(testCase& test) {
		const std::vector<std::pair<std::string, std::string>> ranges = {{"[1e400,9e399]", "9e399 to 1e400"},
			{"[2e400,1.5e401]", "2e400 to 1.5e401"}, {"[-9e399,-1e400]", "-1e400 to -9e399"},
			{"[1e400,9e399,5]", "5 to 1e400"}, {"[12345678901234567891,12345678901234567890]",
			"12345678901234567890 to 12345678901234567891"},
			{"[9223372036854775808,9223372036854775807]", "9223372036854775807 to 9223372036854775808"}};
		for(const auto& [document, range] : ranges) {
			test.answers("the range of " + document, test.ft({"json", "--stdin"}, {.input = document}), 0,
				"[*]: number " + range + "\n");
		}
	}

	const testGroup GROUP("data", {{"conditions on long numbers in tables", conditionsOnTables},
		{"conditions on long numbers in json and stats", conditionsElsewhere},
		{"totals of long numbers", totalsOfColumns}, {"totals with fewer digits", totalsWithFewerDigits},
		{"decimals of totals", decimalsOfTotals},
		{"ranges of long numbers in json", rangesInJson}});
}
