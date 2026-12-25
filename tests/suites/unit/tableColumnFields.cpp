// stats and tally over tables: field names a column, read as ft_table reads it, and a regex over the raw text of a file
// with quoted delimiters is told of ft_table.
#include "testCase.h"

namespace {
	void writeRefunds(testCase& test) {
		test.write("refunds.csv", "id,region,status,note,amount\n1,EU,refunded,\"call before, delivery\",500\n"
			"2,EU,refunded,ok,250\n3,US,refunded,\"a, b\",100\n");
	}

	void headerColumns(testCase& test) {
		test.write("orders.txt", "id;amount_cents\n1;500\n2;250\n");
		const std::string sameCall = R"(ft_table {"file":"orders.txt","columns":"amount_cents"})";
		const programAnswer mean = test.ft({"stats", "--field", "amount_cents", "--stats", "mean", "orders.txt"});
		test.check("stats answers a field that is a header column, whatever the file is called, naming the ft_table call",
			mean.exit == 0
			&& text::startsWith(mean.output, "2 values of amount_cents from 2 rows of orders.txt\nmean    375\n")
			&& mean.says("note: ft_table reads the same column: " + sameCall), mean.all());
		const programAnswer refused = test.ft({"stats", "--field", "amount_cents", "--where-not", "id=1", "orders.txt"});
		test.check("stats still refuses a table column with where_not, which a table condition cannot say, naming the"
			" ft_table call", refused.exit == 1 && refused.complains("this call reads it: " + sameCall), refused.errors);
		test.write("words.csv", "name,size\na,\nb,\n");
		const programAnswer stats = test.ft({"stats", "--field", "size", "words.csv"});
		test.check("stats says a column holds nothing to count",
			stats.exit == 2 && text::startsWith(stats.output, "no numbers in size"), stats.all());
		const programAnswer tally = test.ft({"tally", "--field", "size", "words.csv"});
		test.check("tally says a column holds nothing to count",
			tally.exit == 2 && text::startsWith(tally.output, "no values of size"), tally.all());
	}

	void csvColumns(testCase& test) {
		writeRefunds(test);
		const programAnswer amounts = test.ft({"stats", "--field", "amount", "--where", "region==EU && status==refunded",
			"--stats", "sum,count", "refunds.csv"});
		test.check("stats field names a CSV column and answers over the rows where keeps", amounts.exit == 0
			&& text::startsWith(amounts.output, "2 values of amount from 2 of 3 rows of refunds.csv (where region==EU,"
				" status==refunded)\nsum     750\ncount   2\n")
			&& amounts.says(R"(note: ft_table reads the same column: ft_table {"file":"refunds.csv",)"
				R"("where":["region==EU && status==refunded"],"columns":"amount"})"), amounts.all());
		const programAnswer regions = test.ft({"tally", "--field", "region", "refunds.csv"});
		test.check("tally field names a CSV column and counts its values, naming the ft_table call", regions.exit == 0
			&& text::startsWith(regions.output,
				"3 values of region from 3 rows of refunds.csv, 2 distinct\n      2  EU\n      1  US\n")
			&& regions.says(R"(note: ft_table counts the same column: ft_table {"file":"refunds.csv","by":"region"})"),
			regions.all());
		const programAnswer status = test.ft({"tally", "--field", "status", "--where", "region=US", "refunds.csv"});
		test.check("tally field that is also an access-log field reads the column a table has", status.exit == 0
			&& status.says("1 value of status from 1 of 3 rows of refunds.csv (where region=US), 1 distinct\n"
				"      1  refunded\n"), status.all());
		const programAnswer unknown = test.ft({"tally", "--field", "regoin", "refunds.csv"});
		test.check("tally field naming no column of a CSV lists the columns", unknown.exit == 1
			&& unknown.complains("no column 'regoin'; the columns: id, region, status, note, amount"), unknown.all());
	}

	// A regex over a CSV's raw text splits a quoted field at its comma.
	void quotedCommas(testCase& test) {
		writeRefunds(test);
		const programAnswer stats = test.ft({"stats", "--pattern", R"(^[^,]+,EU,refunded,[^,]*,(\d+)$)", "--stats", "sum",
			"refunds.csv"});
		test.check("stats with a pattern over a CSV with quoted commas notes the lines and the ft_table call", stats.exit == 0
			&& stats.says("note: refunds.csv: 2 lines hold a quoted field with a comma in it")
			&& stats.says(R"(ft_table {"file":"refunds.csv","where":["<column>=<value>"],"sum":"<column>"})"), stats.all());
		const programAnswer tally = test.ft({"tally", "--pattern", "^[^,]+,([^,]+),", "refunds.csv"});
		test.check("tally with a pattern over a CSV with quoted commas notes the ft_table call that counts by a column",
			tally.says("note: refunds.csv: 2 lines hold")
			&& tally.says(R"(ft_table {"file":"refunds.csv","by":"<column>"})"), tally.all());
		test.write("refunds.txt", "id;note;amount\n1;\"late; damaged\";500\n2;ok;250\n");
		const programAnswer semicolons = test.ft({"stats", "--pattern", R"(;(\d+)$)", "refunds.txt"});
		test.check("stats notes quoted delimiters in a file whose first line reads as a header, whatever it is called",
			semicolons.says("note: refunds.txt: 1 line holds a quoted field with a semicolon in it"), semicolons.all());
	}

	void withoutNote(testCase& test) {
		writeRefunds(test);
		const programAnswer whole = test.ft({"stats", "--stats", "sum", "refunds.csv"});
		test.check("stats without a pattern adds no quoted-field note", !whole.says("quoted field"), whole.all());
		test.write("plain.csv", "id,region,amount\n1,EU,500\n2,\"EU\",250\n");
		const programAnswer plain = test.ft({"stats", "--pattern", R"(,EU,(\d+))", "plain.csv"});
		test.check("stats adds no note to a CSV whose quoted fields hold no comma",
			plain.exit == 0 && !plain.says("quoted field"), plain.all());
		test.write("said.log", "GET /a \"x, y\" 200\nGET /b \"z\" 404\n");
		const programAnswer said = test.ft({"tally", "--pattern", R"( (\d+)$)", "said.log"});
		test.check("tally adds no quoted-field note to a file that is no table", said.exit == 0 && !said.says("quoted field"),
			said.all());
	}

	const testGroup GROUP("unit", {{"stats and tally of a header's column", headerColumns},
		{"stats and tally of a CSV's column", csvColumns}, {"stats and tally over quoted commas", quotedCommas},
		{"stats and tally without a quoting note", withoutNote}});
}
