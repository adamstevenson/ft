// Totals of decimals, which table and stats give as exactly as the numbers are written.
#include "testCase.h"
#include "text.h"

namespace {
	// A column by the name n, and what its least, its largest and its sum are.
	struct column {
		std::string name;
		std::string cells;
		std::string range;
		std::string sum;
	};

	const std::vector<column> COLUMNS = {
		{"many prices", text::repeat("19.99\n", 5000), "min 19.99, max 19.99", "99950"},
		{"many tenths", text::repeat("0.1\n", 1000), "min 0.1, max 0.1", "100"},
		{"thousandths", "0.125\n0.125\n0.125\n1.1\n2.2\n", "min 0.125, max 2.2", "3.675"},
		{"either sign", "-0.004\n0.001\n", "min -0.004, max 0.001", "-0.003"},
		{"signs that leave nothing", "-0.1\n-0.2\n0.3\n", "min -0.2, max 0.3", "0"},
		{"mixed decimals", "20\n0.5\n-1.25\n0.0001\n", "min -1.25, max 20", "19.2501"},
		{"many digits", "1234567890123.45\n0.10\n0.45\n", "min 0.1, max 1234567890123.45", "1234567890124"},
		{"a carry into the whole", "999999999999.99\n0.01\n0.01\n", "min 0.01, max 999999999999.99",
			"1000000000000.01"},
		{"tiny ones", "0.0000001\n0.0000002\n", "min 0.0000001, max 0.0000002", "0.0000003"},
		{"long decimals", "0.12345678901234567891\n1\n", "min 0.12345678901234567891, max 1",
			"1.12345678901234567891"},
		{"other notations", "1.5e3\n+2.25\n.5\n2.5E-2\n1.0E-1\n", "min 0.025, max 1500", "1502.875"},
		{"a suffix", "1.15k\n0.07\n9.95M\n", "min 0.07, max 9950000", "9951150.07"},
		{"zeros of every form", ".00\n-.0\n0e99\n0E99999\n.50\n1.25\n12345678901234567.89\n",
			"min 0, max 12345678901234567.89", "12345678901234569.64"},
		{"commas", "\"1,234.56\"\n\"-1,000.01\"\n", "min -1000.01, max 1234.56", "234.55"},
	};

	void sumsOfColumns(testCase& test) {
		for(const column& each : COLUMNS) {
			test.write("n.csv", "n\n" + each.cells);
			test.answers("table sums " + each.name, test.ft({"table", "--sum", "n", "n.csv"}), 0,
				": " + each.sum + "\n");
			const programAnswer profile = test.ft({"table", "n.csv"});
			test.answers("a profile gives the range of " + each.name, profile, 0, each.range + ", mean ");
			test.answers("and their sum", profile, 0, ", sum " + each.sum + "\n");
			const programAnswer stats = test.ft({"stats", "--field", "n", "--stats", "sum", "n.csv"});
			test.answers("stats agrees on " + each.name, stats, 0, "sum     " + each.sum + "\n");
		}
	}

	void statisticsOfDecimals(testCase& test) {
		const programAnswer lines = test.ft({"stats", "--numbers"}, {.input = "0.0012\n0.0034\n"});
		test.answers("small numbers keep their digits", lines, 0,
			"count   2\nsum     0.0046\nmean    0.0023\nmin     0.0012\nmedian  0.0023\nmax     0.0034\n");
		test.answers("a list of many", test.ft({"stats", "--numbers"}, {.input = text::repeat("19.99\n", 5000)}), 0,
			"sum     99950\nmean    19.99\n");
		const std::string halves = "1.004\n0.001\n-0.0\n";
		test.answers("round is judged on the exact sum",
			test.ft({"stats", "--numbers", "--round", "2", "--stats", "sum,max"}, {.input = halves}), 0,
			"sum     1.01\nmax     1\n");
		test.answers("and on that of many digits",
			test.ft({"stats", "--numbers", "--round", "1", "--stats", "sum,min"},
				{.input = "-12345678901234567.05\n-12345678901234567.05\n0.05\n"}), 0,
			"sum     -24691357802469134.1\nmin     -12345678901234567.1\n");
		test.write("n.csv", "n\n0.0001\n0.0002\n9007199254740993\n");
		test.answers("stats gives the exact range of a column",
			test.ft({"stats", "--field", "n", "--stats", "min,max,sum", "n.csv"}), 0,
			"min     0.0001\nmax     9007199254740993\nsum     9007199254740993.0003\n");
	}

	void productsOfColumns(testCase& test) {
		test.write("lines.csv", "id,qty,price\na,3,0.1\na,3,0.1\nb,-7,19.99\nb,1.5,0.0001\n"
			+ text::repeat("c,1,0.1\n", 1000));
		test.answers("a sum of products", test.ft({"table", "--sum", "qty*price", "lines.csv"}), 0, ": -39.32985\n");
		const programAnswer grouped = test.ft({"table", "--by", "id", "--sum", "qty*price,price", "lines.csv"});
		test.answers("and those of groups", grouped, 0, "\na   2     0.6");
		test.answers("of either sign", grouped, 0, "\nb   2     -139.92985");
		test.answers("and of many rows", grouped, 0, "\nc   1000  100 ");
		test.write("long.csv", "a,b\n999999999999999999,999999999999999999\n-0.000000001,1000000000\n");
		test.answers("a product of 36 digits", test.ft({"table", "--sum", "a*b", "long.csv"}), 0,
			": 999999999999999998000000000000000000\n");
	}

	void numbersPastTheDigits(testCase& test) {
		test.write("far.csv", "n\n1e30\n1e-30\n");
		test.answers("numbers too far apart to add exactly are added as they were",
			test.ft({"table", "--sum", "n", "far.csv"}), 0, ": 1.0E+30\n");
		test.answers("and stats agrees", test.ft({"stats", "--field", "n", "--stats", "sum", "far.csv"}), 0,
			"sum     1.0E+30\n");
	}

	void sumsThatAreNotExact(testCase& test) {
		test.write("lost.csv", "n\n1e35\n9e35\n-1e36\n5\n");
		const programAnswer lost = test.ft({"table", "--sum", "n", "lost.csv"});
		test.answers("a sum gives no digit that is not sure", lost, 0, ": 0\n");
		test.answers("and says how far off it may be", lost, 0, "the sum is not exact");
		const programAnswer stats = test.ft({"stats", "--field", "n", "--stats", "sum,mean", "lost.csv"});
		test.answers("so does stats", stats, 0, "sum     0\nmean    0\n");
		test.answers("with the note", stats, 0, "the sum is not exact");
		test.write("half.csv", "n\n1e35\n9e35\n-9.99999999e35\n5\n");
		test.answers("the digits that are sure are given", test.ft({"table", "--sum", "n", "half.csv"}), 0,
			": 1.0E+27\n");
		test.answers("none is made up by rounding",
			test.ft({"stats", "--field", "n", "--stats", "sum", "--round", "2", "half.csv"}), 0, "sum     1.0E+27\n");
		test.write("factors.csv", "k,a,b\nx,1234567890123456789,1234567890123456789\nx,1,1\n");
		test.answers("a product that lost digits is not added as an exact one",
			test.ft({"table", "--sum", "a*b", "factors.csv"}), 0, "a*b: the sum is not exact");
		test.answers("nor in a group", test.ft({"table", "--by", "k", "--sum", "a*b", "factors.csv"}), 0,
			"a*b: the sum is not exact");
		const programAnswer exact = test.ft({"table", "--sum", "a", "factors.csv"});
		test.check("an exact sum has no note", !exact.says("not exact"), exact.all());
	}

	void exactSumsWithoutNote(testCase& test) {
		test.write("export.csv", "amount,qty\n12345678901234567.89,1\n.00,2\n0.01,3\n");
		const programAnswer sums = test.ft({"table", "--sum", "amount,amount*qty", "export.csv"});
		test.check("a zero without a digit before its point leaves sums exact", sums.says("12345678901234567.9\n")
			&& sums.says("12345678901234567.92\n") && !sums.says("not exact"), sums.all());
		test.write("took.txt", "took  0.1 ms\ntook  0.2 ms\ntook 5 ms\ntook 1,234.5 ms\ntook 12345678901234567.89 ms\n");
		const programAnswer taken = test.ft({"stats", "--pattern", "took(.*)ms", "--stats", "sum,min", "took.txt"});
		test.check("so do blanks around the numbers of a pattern", taken.says("sum     12345678901235807.69\n")
			&& taken.says("min     0.1\n") && !taken.says("not exact"), taken.all());
	}

	void longNumbersInRows(testCase& test) {
		const std::string number = "123456789012345678901234567890.12345";
		test.write("long.csv", "k,n\nx," + number + "\n");
		test.answers("a sum in a group is not cut", test.ft({"table", "--by", "k", "--sum", "n", "long.csv"}), 0,
			"  " + number + "\n");
		test.answers("nor is a number in a row", test.ft({"table", "long.csv"}), 0, "\nx  " + number + "\n");
	}

	const testGroup GROUP("data", {{"exact sums of columns", sumsOfColumns},
		{"statistics of decimals", statisticsOfDecimals}, {"exact products of columns", productsOfColumns},
		{"totals past the digits kept", numbersPastTheDigits},
		{"sums that are not exact", sumsThatAreNotExact}, {"exact sums without a note", exactSumsWithoutNote},
		{"long numbers in rows", longNumbersInRows}});
}
