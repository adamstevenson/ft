// ft table: columns summarised, rows kept by where, sums, and JSON Lines.
#include "recordMode.h"
#include "regex.h"
#include "testCase.h"

namespace {
	void writePeople(testCase& test) {
		test.write("people.csv", "id,name,status,score\n1,alice,active,90\n2,bob,closed,40\n3,carol,active,75\n"
			"4,dave,pending,\n5,erin,active,60\n6,\"frank, jr\",closed,10\n");
	}

	// Quoted commas in note and the decoy rows (refunded_partial, EU-UK) must not count.
	void writeOrders(testCase& test) {
		test.write("orders.csv", "id,status,region,amount_cents,note\n1,refunded,EU,1000,\"late, damaged\"\n"
			"2,refunded,EU,2500,\"said \"\"no, thanks\"\"\"\n3,refunded_partial,EU,700,\"half, kept\"\n"
			"4,refunded,EU-UK,900,\"uk, rules\"\n5,shipped,EU,4000,ok\n6,refunded,US,300,\"wrong, size\"\n"
			"7,refunded,EU,50,\"a, b, c\"\n");
	}

	programAnswer kept(const testCase& test, const std::string& file, const std::string& where) {
		return test.ft({"table", "--where", file}, {.input = where + "\n"});
	}

	programAnswer summed(const testCase& test, const std::string& where, const std::string& column = "amount_cents") {
		return test.ft({"table", "--where", "--sum", column, "orders.csv"}, {.input = where + "\n"});
	}

	void columns(testCase& test) {
		writePeople(test);
		const programAnswer run = test.ft({"table", "people.csv"});
		test.check("table opens with rows, columns and the sniffed delimiter", run.exit == 0
			&& text::startsWith(run.output, "people.csv: 6 rows, 4 columns, comma-separated"), run.all());
		test.check("table summarises a text column by its top values",
			regex::matches("~^status\\s+text\\s+0\\s+3\\s+active 3, closed 2, pending 1$~m", run.output), run.output);
		test.check("table summarises a numeric column by min, max, mean and sum, and counts empties",
			regex::matches("~^score\\s+integer\\s+1\\s+5\\s+min 10, max 90, mean 55, sum 275$~m", run.output), run.output);
		test.write("semi.txt", "a;b\n1;2\n3;4\n");
		const programAnswer semicolons = test.ft({"table", "semi.txt"});
		test.check("table sniffs a semicolon delimiter",
			text::startsWith(semicolons.output, "semi.txt: 2 rows, 2 columns, semicolon-separated"), semicolons.all());
	}

	void rows(testCase& test) {
		writePeople(test);
		const programAnswer active = kept(test, "people.csv", "status=active");
		test.check("table sums a numeric column over the rows where keeps, so a total needs no second call",
			regex::matches("~^score\\s+integer\\s+0\\s+3\\s+min 60, max 90, mean 75, sum 225$~m", active.output), active.output);
		const programAnswer both = kept(test, "people.csv", "status=active\nscore>70");
		test.check("table where filters rows and prints them aligned",
			both.says("2 of 6 rows match status=active and score>70")
			&& regex::matches("~^1\\s+alice\\s+active\\s+90$~m", both.output) && !both.says("bob"), both.all());
		const recordedCall cells = recordedCall::of(test, {"table", "--columns", "name,score", "--where", "people.csv"},
			{.input = "name~^(a|f)\n"});
		test.check("table records the selected cells tab-separated, a quoted comma kept in its field",
			cells.data == "alice\t90\nfrank, jr\t10\n", cells.printed);
		const programAnswer misspelt = test.ft({"table", "--columns", "nmae", "people.csv"});
		test.check("table refuses an unknown column and lists the columns", misspelt.exit == 1
			&& misspelt.complains("id, name, status, score"), misspelt.errors);
		const programAnswer none = kept(test, "people.csv", "status=gone");
		test.check("table where that matches nothing exits 2 with a sentence", none.exit == 2 && none.says("no row"),
			none.all());
	}

	void sums(testCase& test) {
		writeOrders(test);
		const recordedCall record = recordedCall::of(test, {"table", "--where", "--sum", "amount_cents", "orders.csv"},
			{.input = "status=refunded,region=EU\n"});
		test.check("table sum states the total over the kept rows, a comma joining two where conditions",
			record.output == "sum of amount_cents over 3 rows (where status=refunded, region=EU): 3550\namount_cents  3550\n",
			record.printed);
		test.check("table sum records column TAB sum", record.data == "amount_cents\t3550\n", record.printed);
		const programAnswer lines = summed(test, "status=refunded\nregion=EU");
		test.check("table sum takes the conditions one per line too",
			lines.says("over 3 rows (where status=refunded, region=EU): 3550"), lines.all());
		const programAnswer anyCase = summed(test, "status=refunded AND region=EU", "AMOUNT_CENTS");
		test.check("table where splits on and, and sum names a column in any case",
			text::startsWith(anyCase.output, "sum of amount_cents over 3 rows") && anyCase.says("3550"), anyCase.all());
		const programAnswer commas = summed(test, "note=a, b, c", "4");
		test.check("table where keeps a condition whole when its comma pieces are not conditions",
			text::startsWith(commas.output, "sum of amount_cents over 1 row (where note=a, b, c): 50"), commas.all());
		const recordedCall two = recordedCall::of(test, {"table", "--sum", "amount_cents,id", "orders.csv"});
		test.check("table sum totals several columns over every row when nothing is kept out",
			text::startsWith(two.output, "sum of amount_cents, id over 7 rows: 9450, 28")
			&& two.data == "amount_cents\t9450\nid\t28\n", two.printed);
		const programAnswer words = test.ft({"table", "--sum", "status", "orders.csv"});
		test.check("table sum notes the cells that are not numbers",
			text::startsWith(words.output, "sum of status over 7 rows: 0")
			&& words.says("note: status: 7 of 7 cells are not numbers"), words.all());
	}

	// where as other languages write it (==, &&, "and", spaces, a quoted value) keeps the rows
	// status=refunded,region=EU keeps; "no row matches" would read as a real answer.
	void whereForms(testCase& test) {
		writeOrders(test);
		for(const std::string& where : Strings{"status==refunded && region==EU", "status==refunded and region==EU",
			"status=refunded region=EU", "status=refunded&&region=\"EU\"", "status = 'refunded', region == EU"}) {
			const programAnswer run = summed(test, where);
			test.check("table where reads " + where + " as status=refunded,region=EU", run.exit == 0
				&& text::startsWith(run.output, "sum of amount_cents over 3 rows") && run.says(": 3550"), run.all());
		}
		const programAnswer doubled = summed(test, "status==refunded");
		test.check("table where reads == as =",
			text::startsWith(doubled.output, "sum of amount_cents over 5 rows (where status==refunded): 4750"), doubled.all());
		const programAnswer quoted = summed(test, "status=refunded, note=\"late, damaged\"");
		test.check("table where keeps a quoted value with a comma whole and compares it without the quotes",
			text::startsWith(quoted.output, "sum of amount_cents over 1 row") && quoted.says(": 1000"), quoted.all());
		test.write("bands.csv", "id,note\n1,rock and roll\n2,rock\n");
		for(const std::string& where : Strings{"note=\"rock and roll\"", "note=rock and roll"}) {
			const programAnswer run = kept(test, "bands.csv", where);
			test.check("table where keeps 'and' inside a value whole: " + where, run.says("1 of 2 rows match"), run.all());
		}
	}

	void whereRefused(testCase& test) {
		writeOrders(test);
		const programAnswer second = kept(test, "orders.csv", "status = refunded region = EU");
		test.check("table where refuses a condition it cannot read, naming the syntax, rather than matching no row",
			second.exit == 1 && second.complains("region in it reads as a second condition")
			&& second.complains("joined by a comma, && or and"), second.all());
		const programAnswer either = kept(test, "orders.csv", "status=refunded || status=shipped");
		test.check("table where refuses either of two conditions, which it cannot read", either.exit == 1
			&& either.complains("asks for either condition") && either.complains("name~^(a|b)$"), either.all());
		const programAnswer misspelt = kept(test, "orders.csv", "status=refunded regoin=EU");
		test.check("table where joined by spaces names a misspelt column instead of matching no row", misspelt.exit == 1
			&& misspelt.complains("no column 'regoin'"), misspelt.all());
	}

	// A row per object, a column per key in first-seen order; a line with no object is left out.
	void jsonLines(testCase& test) {
		const std::string orders = "{\"id\":\"A\",\"region\":\"EU\",\"amount\":10.5}\n"
			"{\"id\":\"B\",\"region\":\"US\",\"amount\":2,\"paid\":true}\n\nnot json\n"
			"{\"region\":\"EU\",\"id\":\"C\",\"amount\":0.1}\n";
		test.write("orders.jsonl", orders);
		const programAnswer run = test.ft({"table", "orders.jsonl"});
		test.check("table reads JSON Lines: a row per object, a column per key in first-seen order", run.exit == 0
			&& text::startsWith(run.output, "orders.jsonl: 3 rows, 4 columns, JSON Lines")
			&& regex::matches("~^id\\s+region\\s+amount\\s+paid$~m", run.output)
			&& regex::matches("~^A\\s+EU\\s+10\\.5$~m", run.output) && regex::matches("~^B\\s+US\\s+2\\s+true$~m", run.output)
			&& run.says("note: 1 line holds no JSON object (first: line 4); left out of the counts"), run.all());
		const programAnswer sum = test.ft({"table", "--where", "--sum", "amount", "orders.jsonl"}, {.input = "region==EU\n"});
		test.check("table where and sum work on JSON Lines columns",
			text::startsWith(sum.output, "sum of amount over 2 rows (where region==EU): 10.6"), sum.all());
		test.write("orders-export.log", orders);
		const programAnswer log = test.ft({"table", "orders-export.log"});
		test.check("table knows JSON Lines by their content whatever the file is called",
			text::startsWith(log.output, "orders-export.log: 3 rows, 4 columns, JSON Lines"), log.all());
	}

	const testGroup GROUP("unit", {{"table columns", columns}, {"table rows", rows}, {"table sums", sums},
		{"table where in other forms", whereForms}, {"table where refused", whereRefused},
		{"table of JSON Lines", jsonLines}});
}
