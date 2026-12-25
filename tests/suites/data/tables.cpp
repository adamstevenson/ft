// Answers of table, stats, tally and tail that were once wrong.
#include "encoding.h"
#include "testCase.h"

namespace {
	const std::string MARK(encoding::BYTE_ORDER_MARK);
	// PCRE gives up on it: there are 2^59 ways to split the run, and none reaches the end.
	const std::string BACKTRACKING = R"(^(\d+)+$)";
	const std::string TOO_HARD = std::string(60, '1') + "!";
	const std::string NOT_CHECKED =
		"1 line could not be checked: the pattern takes too many steps on it, or it is not UTF-8";

	void numbersOfCells(testCase& test) {
		test.write("amounts.csv", "name,amount\na,\"1,234\"\nb,2k\nc,30\nd,n/a\ne,1e999\nf,\n");
		test.answers("where reads numbers as sums do",
			test.ft({"table", "--where", "amounts.csv"}, {.input = "amount>1,000"}), 0,
			"2 of 6 rows match amount>1,000");
		test.answers("where counts the cells that are no number",
			test.ft({"table", "--where", "amounts.csv"}, {.input = "amount>1"}), 0,
			"note: amount>1: 2 cells are not numbers, so it does not hold there");
		test.answers("where that keeps no row says which cells are no number",
			test.ft({"table", "--where", "amounts.csv"}, {.input = "amount>9k"}), 2,
			"no row matches amount>9k; amount>9k: 2 cells are not numbers, so it does not hold there");
		test.answers("a number too large to hold is text", test.ft({"table", "--sum", "amount", "amounts.csv"}), 0,
			"sum of amount over 6 rows: 3264");
		test.answers("stats reads a column as table does", test.ft({"stats", "--field", "amount", "amounts.csv"}), 0,
			"sum     3264\n");
		test.answers("stats says how it read a column", test.ft({"stats", "--field", "amount", "amounts.csv"}), 0,
			"note: 1 cell written with thousands commas (1,234 read as 1234) and 1 cell written with a k or M suffix");
		test.answers("stats --where on a column says what it could not judge",
			test.ft({"stats", "--field", "amount", "--where", "amount>1", "amounts.csv"}), 0,
			"note: amount>1: 2 cells are not numbers");
	}

	void digitsOfNumbers(testCase& test) {
		test.write("small.csv", "rate,id\n0.0012,9007199254740993\n0.0034,9007199254740995\n");
		test.answers("small values keep digits", test.ft({"table", "small.csv"}), 0,
			"min 0.0012, max 0.0034, mean 0.0023, sum 0.0046");
		test.answers("whole numbers keep every digit", test.ft({"table", "small.csv"}), 0,
			"min 9007199254740993, max 9007199254740995");
		test.answers("a sum of whole numbers keeps every digit", test.ft({"table", "--sum", "id", "small.csv"}), 0,
			": 18014398509481988");
	}

	void valuesNotAllCounted(testCase& test) {
		std::string values = "value\n";
		for(int number = 0; number < 100000; number++) values += "v" + std::to_string(number) + "\n";
		test.write("many.csv", values + text::repeat("late\n", 500));
		test.answers("no ranking of values that were not all counted", test.ft({"table", "--limit", "0", "many.csv"}), 0,
			"too many to rank, e.g. v0");
	}

	void rowsAsWritten(testCase& test) {
		test.write("joined.csv",
			MARK + "\"id\",,\"name, full\"\n1,x,\"two\nlines\"\n" + MARK + "\"id\",,\"name, full\"\n2,y,b\n");
		test.answers("a repeated header with a blank name and a byte order mark is one", test.ft({"table", "joined.csv"}), 0,
			"1 row repeats the header (first: line 4)");
		test.answers("a byte order mark hides no quote", test.ft({"table", "--columns", "name, full", "joined.csv"}), 1,
			"no column 'name'; the columns: id, column 2, name, full");
		test.write("open.csv", "a,b\n1,2\n3,\"never closed\n5,6\n");
		test.answers("a quote that is never closed is said", test.ft({"table", "open.csv"}), 0,
			"a quote in the row of line 3 is never closed, so the rest of the file was read as one cell");
		test.write("marked.jsonl", MARK + "{\"a\":1}\n{\"a\":2}\n");
		test.answers("a byte order mark before JSON Lines", test.ft({"table", "marked.jsonl"}), 0, "2 rows, 1 column");
	}

	void blankLines(testCase& test) {
		test.write("blank-first.csv", "\n   \r\nid,amount\n1,5\n2,7\n");
		test.answers("blank lines before the header are no header", test.ft({"table", "blank-first.csv"}), 0,
			"blank-first.csv: 2 rows, 2 columns, comma-separated");
		test.answers("nor for stats", test.ft({"stats", "--field", "amount", "blank-first.csv"}), 0, "sum     12\n");
		test.write("blank-marked.txt", MARK + "\nid;amount\n1;5\n");
		test.answers("nor with a byte order mark", test.ft({"table", "blank-marked.txt"}), 0,
			"1 row, 2 columns, semicolon-separated");
		test.write("empty-row.tsv", "a\tb\n1\t2\n\t\n");
		test.answers("a row of empty cells between tabs is a row", test.ft({"table", "empty-row.tsv"}), 0,
			"2 rows, 2 columns");
	}

	void rowsWithoutNames(testCase& test) {
		test.write("lists.jsonl", "[1,2]\n[3,4]\n");
		test.answers("JSON Lines without an object are not called empty", test.ft({"table", "lists.jsonl"}), 2,
			"lists.jsonl: no line holds a JSON object with a key");
		test.write("nameless.jsonl", "{\"\":1,\"a\":2}\n{\"\":2,\"a\":3}\n");
		test.answers("a key without a name groups nothing unasked", test.ft({"table", "--sum", "a", "nameless.jsonl"}), 0,
			"sum of a over 2 rows: 5");
		test.write("broken-cells.csv", "text,n\n\"line1\nline2\",1\n\"line1\nline2\",2\nx,3\n");
		test.answers("the commonest values stay on their row", test.ft({"table", "--limit", "0", "broken-cells.csv"}), 0,
			"line1 line2 2, x 1");
		test.answers("and so does a value counted", test.ft({"tally", "--field", "text", "broken-cells.csv"}), 0,
			"      2  line1 line2\n      1  x\n");
	}

	void groupedRows(testCase& test) {
		test.write("groups.csv", "region,amount\nEU,\"1,000\"\nEU,none\nUS,5\nUS,gone\n");
		const programAnswer grouped =
			test.ft({"table", "--by", "region", "--sum", "amount", "--mean", "amount", "groups.csv"});
		test.answers("grouped totals say what is no number", grouped, 0,
			"note: amount: 2 of 4 cells are not numbers, so the totals leave them out");
		test.answers("grouped totals say how a number was read", grouped, 0,
			"note: amount: 1 cell written with thousands commas (1,000 read as 1000) were read as numbers");

		test.write("orders.csv", "area,state,owed,\"a,b\"\nN,open,5,1\nN,shut,7,1\nS,open,1,2\nN,open,2,2\n");
		test.answers("several columns group together",
			test.ft({"table", "--by", "area,state", "--sum", "owed", "orders.csv"}), 0,
			"3 groups by area, state over 4 rows\narea  state  rows  sum owed\nN     open   2     7\nN     shut   1     7\n"
			"S     open   1     1\n");
		test.answers("a column whose name holds a comma is one", test.ft({"table", "--by", "a,b", "orders.csv"}), 0,
			"2 groups by a,b over 4 rows");
		test.answers("statistics may stand apart by blanks",
			test.ft({"stats", "--field", "owed", "--stats", "count sum p50", "--method", "nearest-rank", "orders.csv"}), 0,
			"count   4\nsum     15\np50     2\n");
	}

	void conditions(testCase& test) {
		test.write("authors.csv", "author,city\nO'Brien,L'Aquila\n't Hooft,'s Hertogenbosch\n\"x, y\",\"a and b\"\n");
		for(const std::string given : {"author=O'Brien and city=L'Aquila", "author=O'Brien&&city=L'Aquila",
			"author=O'Brien, city=L'Aquila", "author=O'Brien city=L'Aquila", "author='t Hooft and city='s Hertogenbosch",
			"author=\"x, y\",city='a and b'", "author = 'x, y'&&city=\"a and b\""}) {
			test.answers("two conditions: " + given, test.ft({"table", "--where", "authors.csv"}, {.input = given}), 0,
				"1 of 3 rows match");
		}
		test.write("notes.csv", "note,score\n\"a, b\",5\n\"a, b\",9\nc,5\n");
		test.answers("the call for a median holds a condition with a comma",
			test.ft({"table", "--where", "notes.csv"}, {.input = "note=a, b\nscore>4"}), 0,
			R"(field=score where="note=a, b && score>4")");
		test.answers("which stats reads",
			test.ft({"stats", "--field", "score", "--where", "note=a, b && score>4", "--stats", "median", "notes.csv"}), 0,
			"median  7\n");
		test.answers("and one in quotes", test.ft({"table", "--where", "notes.csv"}, {.input = "note=\"a, b\""}), 0,
			R"(where="note=\"a, b\"")");
		test.write("say \"hi\".csv", "n\n1\n2\n");
		test.answers("and a path with quotes", test.ft({"table", "say \"hi\".csv"}), 0,
			R"(ft_stats files=["say \"hi\".csv"] field=n)");
	}

	void numbersInLines(testCase& test) {
		const std::vector<std::pair<std::string, std::string>> numbers = {{"1e5", "100000"}, {"1.0E-1", "0.1"},
			{"1,234", "1234"}, {".5", "0.5"}, {"-7", "-7"}, {"2.5k", "2500"}, {"12e4567", "12"}, {"5 ms", "5"},
			{"shard-12 done", "12"}, {"x -3", "-3"}, {"x=-4", "-4"}, {"10-20", "10"}};
		for(const auto& [line, number] : numbers) {
			test.answers("the number of '" + line + "'", test.ft({"stats", "--numbers", "--stats", "sum"}, {.input = line}), 0,
				"sum     " + number + "\n");
		}
		test.write("app.log", "took 1,234 ms\ntook 6 ms\n");
		test.answers("a number with commas in a log", test.ft({"stats", "--stats", "sum", "app.log"}), 0, "sum     1240\n");
		test.write("bare.csv", "100,200\n300,400\n");
		test.answers("commas in a CSV part its fields", test.ft({"stats", "--stats", "sum", "bare.csv"}), 0, "sum     400\n");
		test.answers("a match that is no number is counted",
			test.ft({"stats", "--pattern", R"(^(\S+))", "--numbers"}, {.input = "1\nsoon\n"}), 0,
			"note: 1 match is not a number; left out");
	}

	void nearestRanks(testCase& test) {
		Strings hundred;
		for(int number = 1; number <= 100; number++) hundred.push_back(std::to_string(number));
		for(const std::string rank : {"7", "55", "56"}) {
			test.answers("nearest rank p" + rank + " of 100",
				test.ft({"stats", "--numbers", "--method", "nearest", "--stats", "p" + rank}, {.input = text::join("\n", hundred)}),
				0, " " + rank + "\n");
		}
	}

	void linesTooHardToMatch(testCase& test) {
		test.write("hard.log", "11\n" + TOO_HARD + "\n");
		test.answers("tally says which lines it could not check",
			test.ft({"tally", "--pattern", BACKTRACKING, "hard.log"}), 0,
			"note: " + NOT_CHECKED);
		test.answers("tally of nothing says it too", test.ft({"tally", "--where", "took", "--pattern", "x", "hard.log"}), 2,
			"no values");
		test.answers("a filter that could not be checked", test.ft({"tally", "--where-not", BACKTRACKING, "hard.log"}), 2,
			"; " + NOT_CHECKED);
		test.answers("stats says which lines it could not check",
			test.ft({"stats", "--pattern", BACKTRACKING, "hard.log"}), 0,
			"note: " + NOT_CHECKED);
		test.answers("tail says which lines it could not check", test.ft({"tail", "--pattern", BACKTRACKING, "hard.log"}), 0,
			"note: " + NOT_CHECKED);
		test.write("hard-access.log",
			"127.0.0.1 - - [10/Oct/2000:13:55:36 -0700] \"GET " + TOO_HARD + " HTTP/1.0\" 200 5\n");
		test.answers("nor of a field of an access log",
			test.ft({"tally", "--field", "path", "--pattern", BACKTRACKING, "hard-access.log"}), 2, "; " + NOT_CHECKED);
	}

	void cellsTooHardToMatch(testCase& test) {
		test.write("hard.csv", "text,n\n" + TOO_HARD + ",1\n11,2\n");
		test.answers("a condition says which cells it could not check",
			test.ft({"table", "--where", "hard.csv"}, {.input = "text!~" + BACKTRACKING}), 2, "1 cell could not be checked");
		test.answers("tally says which cells of a column it could not check",
			test.ft({"tally", "--field", "text", "--pattern", BACKTRACKING, "hard.csv"}), 0,
			"note: 1 cell could not be checked: the pattern takes too many steps on it");
		test.answers("and says so when it counted none",
			test.ft({"tally", "--field", "text", "--where", "n=1", "--pattern", BACKTRACKING, "hard.csv"}), 2,
			"(where n=1); 1 cell could not be checked");
	}

	void entriesOfLogs(testCase& test) {
		const std::vector<std::pair<std::string, std::string>> logs = {
			{"levels first", "ERROR db down\nDEBUG retry\nTRACE x\n[debug] y\napp.VERBOSE z\nNOTICE: n\nINFO ok\n"},
			{"JSON", "{\"level\":\"error\",\"m\":\"db down\"}\n{\"time\":1,\"level\":\"debug\"}\n{\"level\":20}\n"},
			{"logfmt", "level=error m=\"db down\"\nts=1 level=debug m=a\nlevel=silly\n"},
		};
		for(const auto& [form, lines] : logs) {
			const std::string name = "entries/" + form + ".log";
			test.write(name, lines);
			test.answers("an entry of a level not counted is no part of the one above: " + form,
				test.ft({"tail", "--pattern", "db down", name}), 0, "the last 1 line matching pattern");
		}
		test.write("entries/trace.log", "ERROR a\n\tat Foo(level=3)\nCaused by: x.IOException: level: 5\nINFO b\n");
		test.answers("a trace that speaks of a level stays with its error",
			test.ft({"tail", "--pattern", "ERROR", "entries/trace.log"}), 0, "the last 3 lines matching pattern");
		test.write("entries/causes.log", text::repeat("ERROR a\nDEBUG: retry\n", 3));
		const programAnswer causes = test.ft({"tail", "entries/causes.log"});
		test.check("DEBUG is the cause of no error", !text::contains(causes.all(), "root cause"), causes.all());
	}

	void countedValues(testCase& test) {
		test.write("visits.csv", "at,who\n2031-01-02T09:15,a\n2031-01-02T10:30,b\n2031-01-03T09:45,c\n,d\nunknown,e\n");
		// The doubled backslashes of a pattern that was escaped once too often.
		const programAnswer hours = test.ft({"tally", "--field", "at", "--pattern", R"(T(\\d\\d))", "visits.csv"});
		test.answers("a pattern beside a column takes its values from that column", hours, 0,
			R"(3 values of T(\d\d) in at from 5 rows of visits.csv, 2 distinct)");
		test.answers("and says what it left out", hours, 0, "note: 1 value of at the pattern does not match, left out");
		test.answers("and that it found nothing",
			test.ft({"tally", "--field", "at", "--pattern", R"(Z(\d))", "visits.csv"}), 2,
			R"(no values of Z(\d) in at from 5 rows of visits.csv)");
		test.write("cased.csv", "id,n\nAb,1\nab,2\n cd ,3\ncd,4\n");
		const programAnswer counted = test.ft({"tally", "--field", "id", "cased.csv"});
		test.answers("values that differ in letter case alone are said", counted, 0,
			", 3 distinct, 2 when letter case is ignored: ignore_case=true counts them as one");
		test.answers("and those that stood in spaces", counted, 0, "note: 1 value stood in spaces, which were left out");
		test.answers("groups that differ in letter case alone are said", test.ft({"table", "--by", "id", "cased.csv"}), 0,
			"note: 2 groups when letter case is ignored: ft_tally field=id ignore_case=true counts them as one");
		test.answers("an unknown order is refused with nothing found too",
			test.ft({"tally", "--sort", "name", "--pattern", "zzz", "cased.csv"}), 1, "--sort takes count");
		test.write("counted/a.txt", "x1\n");
		test.write("counted/deep/b.txt", "x1\nx2\n");
		test.write("counted/program", std::string("\0x1\n", 4));
		test.answers("a folder is counted with those below it, its programs left out",
			test.ft({"tally", "--pattern", R"(x\d)", "counted"}), 0, "3 values from 3 lines, 2 distinct");
	}

	void limitedGroups(testCase& test) {
		std::string rows = "id,amount\n";
		for(int number = 100; number < 220; number++) rows += std::to_string(number) + ",1\n";
		test.write("ids.csv", rows);
		const programAnswer two = test.ft({"table", "--by", "id", "--limit", "2", "ids.csv"});
		test.answers("limit is how many groups are shown", two, 0,
			"100  1\n101  1\nnote: 118 more groups; limit=N shows more");
		test.answers("50 groups are shown without one", test.ft({"table", "--by", "id", "ids.csv"}), 0,
			"note: 70 more groups");
		for(const std::string& flag : Strings{"--by", "--sum"}) {
			test.answers("columns given with " + flag + " is said to be unused",
				test.ft({"table", flag, "amount", "--columns", "id", "ids.csv"}), 0, "note: columns was not used");
		}
	}

	void namesWithLineBreaks(testCase& test) {
		test.write("broken.csv", "\"a\nb\",c\n1,2\n3,4\n");
		const std::string listed = "the columns: a b, c";
		test.answers("a name with a line break stays on its line", test.ft({"table", "broken.csv"}), 0,
			"\na b     integer ");
		test.answers("and in the list of columns", test.ft({"table", "--by", "zz", "broken.csv"}), 1, listed);
		test.answers("and in that of stats", test.ft({"stats", "--field", "zz", "broken.csv"}), 1, listed);
	}

	void keysOfTheirOwn(testCase& test) {
		constexpr long long MOST_SECONDS = 6;
		std::string rows;
		for(int number = 0; number < 20000; number++) {
			const std::string written = std::to_string(number);
			rows += "{\"id" + written + "\":" + written + "}\n";
		}
		test.write("keys.jsonl", rows);
		test.answers("objects that each have another key",
			test.ft({"table", "--sum", "id19999", "keys.jsonl"}, {.processorLimit = MOST_SECONDS}), 0,
			"sum of id19999 over 20000 rows: 19999");
		test.write("some.jsonl", "{\"a\":1,\"b\":2}\n{\"b\":3}\n{\"a\":4,\"late\":5}\n");
		const programAnswer some = test.ft({"table", "some.jsonl"});
		test.answers("a key an object lacks is counted as empty", some, 0,
			"a       integer      1         2  min 1, max 4, mean 2.5, sum 5");
		test.answers("and is so in its row", some, 0, "\n1  2\n   3\n4     5\n");
		test.answers("a key past the first line is a column of tally",
			test.ft({"tally", "--field", "late", "some.jsonl"}), 0, "1 value of late from 3 rows of some.jsonl");
	}

	void numbersPastADouble(testCase& test) {
		test.write("long.csv", "id\n9007199254740993\n9007199254740994\n");
		test.answers("stats says which digits it lost", test.ft({"stats", "--field", "id", "long.csv"}), 0,
			"note: 1 cell holds a whole number of more digits than are worked with here (9007199254740993 read as "
			"9007199254740992)");
		test.answers("for numbers given too", test.ft({"stats", "--numbers"}, {.input = "-9007199254740993\n"}), 0,
			"note: 1 value holds a whole number of more digits");
		const programAnswer exact =
			test.ft({"stats", "--numbers"}, {.input = "9007199254740992\n1e300\n0009007199254740994\n"});
		test.check("and nothing of those it holds", !text::contains(exact.all(), "more digits"), exact.all());
		test.answers("a sum past the largest number is said",
			test.ft({"stats", "--numbers"}, {.input = "1e308\n1e308\n"}), 0,
			"note: not worked out, as a sum on the way goes past the largest number ft holds (1.8e308): sum, mean");
	}

	const testGroup GROUP("data", {{"numbers of cells", numbersOfCells}, {"digits of numbers", digitsOfNumbers},
		{"values not all counted", valuesNotAllCounted}, {"rows as written", rowsAsWritten}, {"blank lines", blankLines},
		{"rows without names", rowsWithoutNames}, {"grouped rows", groupedRows}, {"conditions", conditions},
		{"numbers in lines", numbersInLines}, {"nearest ranks", nearestRanks},
		{"lines too hard to match", linesTooHardToMatch}, {"cells too hard to match", cellsTooHardToMatch},
		{"entries of logs", entriesOfLogs}, {"counted values", countedValues},
		{"limited groups", limitedGroups}, {"names with line breaks", namesWithLineBreaks},
		{"keys of their own", keysOfTheirOwn, company::none}, {"numbers past a double", numbersPastADouble}});
}
