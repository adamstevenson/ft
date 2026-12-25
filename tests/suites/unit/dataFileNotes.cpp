// What ft show, table, grep and hash say of the data they read, so that nothing is counted by eye: the call that counts
// it, the numbers read from other spellings, the columns matched, and the files a comparison left out.
#include "encoding.h"
#include "folderCalls.h"
#include "testCase.h"

namespace {
	const std::string BY_EYE = "how answers go wrong";

	std::string catalog() {
		Strings photos;
		for(int number = 1; number <= 12; number++) {
			photos.push_back("                {\n                    \"file\": \"p" + std::to_string(number) + ".jpg\",\n"
				"                    \"rating\": " + std::to_string(number % 6) + ",\n"
				"                    \"hidden\": false\n                }");
		}
		return "{\n    \"albums\": [\n        {\n            \"id\": \"a\",\n            \"photos\": [\n"
			+ text::join(",\n", photos) + "\n            ]\n        }\n    ]\n}";
	}

	void wholeReads(testCase& test) {
		test.write("catalog.json", catalog());
		const programAnswer json = test.ft({"show", "catalog.json"});
		test.check("a whole JSON read names ft_json and lists the arrays of records it holds", json.exit == 0
			&& json.says("catalog.json: ") && json.says(R"(lines of JSON; ft_json path="..<key>[*]" where="<field>>=N")")
			&& json.says("arrays of records here: albums (1 object), photos (12 objects)")
			&& json.says("a count taken by reading the lines is " + BY_EYE), json.all());
		std::string rows = "order_id\talbum\tqty\tunit_price\tstatus\n";
		for(int order = 1; order <= 14; order++) rows += "L" + std::to_string(order) + "\ta\t2\t4.50\tpaid\n";
		test.write("prints.tsv", rows);
		const programAnswer table = test.ft({"show", "prints.tsv"});
		test.check("a whole TSV read names ft_table with its columns and a product sum", table.exit == 0
			&& table.says("prints.tsv: 14 rows, columns order_id, album, qty, unit_price, status;"
				R"( ft_table where=, by= and sum="qty*unit_price")"), table.all());
		const programAnswer range = test.ft({"show", "prints.tsv", "1", "5"});
		test.check("a ranged read of a data file gets no count note", range.exit == 0 && !range.says(BY_EYE), range.all());
		test.write("joined.csv", text::repeat("id,qty\n" + text::repeat("a,2\n", 7), 3) + "\n");
		const programAnswer joined = test.ft({"show", "joined.csv"});
		test.check("the rows of a file joined from several are counted without their headers", joined.exit == 0
			&& joined.says("joined.csv: 21 rows (not counting 2 lines that repeat the header), columns id, qty; ft_table"),
			joined.all());
	}

	void zones(testCase& test) {
		test.write("events.log", "2026-03-07T21:58:12Z backup.start\n2026-03-08 01:19:00 America/Chicago backup.snapshot\n"
			"2026-03-08T10:02:44+01:00 deploy.done\n");
		const programAnswer several = test.ft({"show", "events.log"});
		test.check("a whole read of times in several zones names ft_time for converting and subtracting them",
			several.exit == 0 && several.says("events.log: its times are written in 3 zones (Z, America/Chicago, +01:00);"
				" ft_time"), several.all());
		test.write("one-zone.log", "2026-03-07T21:58:12Z a\n2026-03-08T01:19:00Z b\n");
		const programAnswer one = test.ft({"show", "one-zone.log"});
		test.check("times all in one zone get no zone note", one.exit == 0 && !one.says("zones ("), one.all());
	}

	void tableNotes(testCase& test) {
		test.write("sales.tsv", "week\tstore\tunits\nW1\ta\t1,400\nW1\tb\t178\nW1\tc\t9.95k\nW2\ta\t2.5M\nW2\tb\tn/a\n");
		const programAnswer units = test.ft({"table", "--sum", "units", "sales.tsv"});
		test.check("a sum reads numbers written with thousands commas and k or M suffixes",
			units.exit == 0 && units.says("sum of units over 5 rows: 2511528"), units.all());
		test.check("and a note says how many cells were read that way, with an example of each", units.says("units: 1 cell"
			" written with thousands commas (1,400 read as 1400) and 2 cells written with a k or M suffix (9.95k read as 9950)"
			" were read as numbers"), units.output);
		test.check("and text that is no number is still left out and said", units.says("units: 1 of 5 cells are not numbers"),
			units.output);
		std::string requests = "ts,status,latency_ms\n";
		for(int request = 1; request <= 10; request++) {
			requests += "t" + std::to_string(request) + ",200," + std::to_string(request * 10) + "\n";
		}
		test.write("requests.csv", requests + "t11,500,999\n");
		const programAnswer profile = test.ft({"table", "--where", "requests.csv"}, {.input = "status=200\n"});
		test.check("a table profile names the ft_stats call for a median, with its conditions and a varying column",
			profile.exit == 0 && profile.says("median and percentiles, which this profile does not give: ft_stats"
				R"( files=["requests.csv"] field=latency_ms where="status=200" stats=median,p95)"), profile.all());
		const programAnswer sum = test.ft({"table", "--sum", "latency_ms", "requests.csv"});
		test.check("a sum gets no median note", sum.exit == 0 && !sum.says("median and percentiles"), sum.all());
	}

	void matchedColumns(testCase& test) {
		test.write("lines.csv", "sku,region,qty,unit_price,status,note\nA,EU,2,10.5,paid,\nB,EU,3,2,refunded,\n"
			"C,US,1,100,paid,refunded twice\nD,US,x,5,paid,\n");
		const programAnswer refunds = test.ft({"grep", "-c", "refunded", "lines.csv"});
		test.check("grep of a CSV names on its verdict the columns its matches fell in and the ft_table call that counts by"
			" column", refunds.exit == 0 && text::contains(refunds.verdict(), "; lines.csv has a header row; the matches fall in"
			R"( columns status (1), note (1); ft_table where="status~refunded" counts the rows by column)"), refunds.all());
		const std::string names = "id,name,city\n1,René,Lyon\n2,Ann,Montréal\n3,Zoé,Paris\n";
		test.write("names.csv", encoding::converted(names, "ISO-8859-1", "UTF-8").value_or(""));
		const programAnswer latin = test.ft({"grep", "-c", "é", "names.csv"});
		test.check("a Latin-1 CSV is read decoded for its columns, as the search reads it",
			latin.says("the matches fall in columns name (2), city (1)"), latin.all());
		const programAnswer across = test.ft({"grep", "-c", "^[^,]*,[^é]*é", "names.csv"});
		test.check("a pattern that matches only across a column boundary says the count is of lines, not of a column",
			text::contains(across.verdict(), "; in names.csv 3 matching lines match only across a column boundary, so the count"
				" is of lines"), across.all());
	}

	// So a copy under another name is not taken for absent.
	void comparedFiles(testCase& test) {
		test.write("a/x.jpg", "same");
		test.write("a/export.jpg", "same");
		test.write("b/x.jpg", "other");
		const programAnswer filtered = folderCalls::ft(test, {"hash", "--compare", "--name", "x.jpg", test.folder()});
		test.check("a filtered compare says how many files under the folder it compared",
			filtered.exit == 0 && filtered.says("picked 2 of the 3 files under"), filtered.all());
		test.check("... and that a copy under another name was not compared", filtered.says(
			"a copy under another name was not compared: drop the filter to compare all 3"), filtered.output);
		const std::string onlyGiven = "only the 2 files given were compared; 1 more file under";
		const programAnswer given = folderCalls::ft(test, {"hash", "--compare", "a/x.jpg", "b/x.jpg"});
		test.check("a compare of files given one by one names the rest of their shared folder on its verdict line",
			given.exit == 0 && text::contains(given.verdict(), "all 2 files differ; no duplicates; " + onlyGiven)
			&& given.says("was not, so a copy under another name would be missed: give the folder to compare all 3"),
			given.all());
		const programAnswer plain = folderCalls::ft(test, {"hash", "a/x.jpg", "b/x.jpg"});
		test.check("a plain hash of files given one by one names the rest of their shared folder too",
			plain.exit == 0 && plain.says(onlyGiven), plain.all());
		const programAnswer whole = folderCalls::ft(test, {"hash", "--compare", test.folder()});
		test.check("a compare of a whole folder gets no scope note", whole.exit == 0 && !whole.says("another name"),
			whole.all());
	}

	const testGroup GROUP("unit", {{"show of whole data files", wholeReads}, {"show of times in several zones", zones},
		{"table notes on numbers", tableNotes}, {"grep names the columns matched", matchedColumns},
		{"hash names the files not compared", comparedFiles}});
}
