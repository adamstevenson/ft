// tally, stats and tail over the files they are given: which files a folder or a glob names, which of them have the
// column asked for, and which part of a log is new.
#include "testCase.h"

namespace {
	void columnOfSeveralFiles(testCase& test) {
		test.write("sold/a.csv", "name,amount\na,1\nb,2\n");
		test.write("sold/b.csv", "name,amount\na,3\n");
		for(const std::string& given : Strings{"sold", "sold/*.csv"}) {
			test.answers("tally reads a column in " + given, test.ft({"tally", "--field", "name", given}), 0,
				"3 values of name from 3 rows of 2 files, 2 distinct");
			test.answers("stats reads a column in " + given, test.ft({"stats", "--field", "amount", given}), 0,
				"sum     6\n");
		}
		test.write("sold/c.csv", "name,price\na,3\n");
		test.answers("a file without the column is named", test.ft({"stats", "--field", "amount", "sold"}), 1,
			"sold/c.csv: no column 'amount'; the columns: name, price");
	}

	void filesWithoutHeader(testCase& test) {
		test.write("parts/a.csv", "name,amount\na,1\n");
		test.write("parts/b.csv", "");
		test.write("parts/c.csv", "name,amount\nb,2\n");
		const programAnswer counted =
			test.ft({"stats", "--field", "amount", "parts/a.csv", "parts/b.csv", "parts/c.csv"});
		test.answers("an empty file among several stops no column", counted, 0, "sum     3\n");
		test.answers("and is said", counted, 0, "note: parts/b.csv: empty, no header row");
	}

	void filesNamedTwice(testCase& test) {
		test.write("logs/a.log", "x\ny\n");
		const std::vector<Strings> ways = {{"logs", "logs/a.log"}, {"logs/a.log", "./logs/a.log"},
			{"logs/*.log", "logs"}};
		for(const Strings& given : ways) {
			Strings call = {"tally", "--pattern", "x"};
			call.insert(call.end(), given.begin(), given.end());
			test.answers("a file that " + text::join(" and ", given) + " name is counted once", test.ft(call), 0,
				"1 value from 2 lines");
		}
	}

	// As logrotate does with copytruncate, where the log has grown past the last read by the time of the next.
	void logWrittenAgain(testCase& test) {
		test.write("app.log", "old 1\nold 2\n");
		test.ft({"tail", "app.log"});
		test.append("app.log", "old 3\n");
		test.answers("lines added are the new ones", test.ft({"tail", "app.log"}), 0, "app.log: 1 new line since");
		programAnswer::ofShell("printf 'new 1\\nnew 2\\nnew 3\\nnew 4\\n' > app.log");
		const programAnswer again = test.ft({"tail", "app.log"});
		test.answers("a log cut and written again is said", again, 0,
			"app.log was cut and written again since the last read; read from the start");
		test.answers("and read from its start", again, 0, "new 1\nnew 2\nnew 3\nnew 4\n");
		test.answers("and then has nothing new", test.ft({"tail", "app.log"}), 2, "no new lines");
	}

	void quotedFieldsOfSeveralFiles(testCase& test) {
		test.write("sold/a.csv", "name,amount\na,1\n");
		test.write("sold/b.csv", "name,amount\n\"b, c\",3\n");
		const std::string note = "note: sold/b.csv: 1 line holds a quoted field with a comma in it";
		for(const std::string& given : Strings{"sold/b.csv", "sold", "sold/*.csv"}) {
			test.answers("tally with a pattern says which file of " + given + " it may misread",
				test.ft({"tally", "--pattern", "^([^,]+),", given}), 0, note);
			test.answers("stats says it of " + given, test.ft({"stats", "--pattern", ",(\\d+)$", given}), 0, note);
		}
	}

	const testGroup GROUP("data", {{"a column of several files", columnOfSeveralFiles},
		{"quoted fields of several files", quotedFieldsOfSeveralFiles},
		{"files without a header", filesWithoutHeader}, {"files named twice", filesNamedTwice},
		{"a log written again", logWrittenAgain}});
}
