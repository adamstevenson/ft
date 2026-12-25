// Rows grouped by ft table, sums of a product of two columns, the percentile methods of ft stats and tally by value.
#include "regex.h"
#include "testCase.h"

namespace {
	void groups(testCase& test) {
		test.write("sales.csv", "region,amount\nEU,10\nUS,5\nEU,20\nAPAC,7\nUS,15\nLATAM,1\nregion,amount\nEU,30\nAPAC,3\n");
		const programAnswer run = test.ft({"table", "--by", "region", "--sum", "amount", "--mean", "amount", "sales.csv"});
		test.check("table by groups rows with count, sum and mean as counted by hand", run.exit == 0
			&& text::startsWith(run.output, "4 groups by region over 8 rows")
			&& regex::matches(R"(~^APAC\s+2\s+10\s+5$~m)", run.output) && regex::matches(R"(~^EU\s+3\s+60\s+20$~m)", run.output)
			&& regex::matches(R"(~^LATAM\s+1\s+1\s+1$~m)", run.output) && regex::matches(R"(~^US\s+2\s+20\s+10$~m)", run.output),
			run.all());
		test.check("table leaves a repeated header row out of the counts and says so",
			run.says("note: 1 row repeats the header (first: line 8); left out of the counts"), run.output);
		const programAnswer recorded = test.ft({"--records", "table", "--by", "region", "--sum", "amount", "sales.csv"});
		test.check("table by hands on group, rows and sum", text::contains(recorded.json()["data"].text(), "EU\t3\t60\n"),
			recorded.output);
		const programAnswer refused = test.ft({"table", "--mean", "amount", "sales.csv"});
		test.check("table refuses mean without by", refused.exit == 1 && refused.complains("--mean goes with --by"),
			refused.errors);
	}

	void products(testCase& test) {
		test.write("lines.csv", "sku,region,qty,unit_price,status,note\nA,EU,2,10.5,paid,\nB,EU,3,2,refunded,\n"
			"C,US,1,100,paid,refunded twice\nD,US,x,5,paid,\n");
		const programAnswer grouped = test.ft({"table", "--sum", "qty*unit_price", "--by", "region", "--where", "lines.csv"},
			{.input = "status=paid\n"});
		test.check("table sums a product of two columns per group", grouped.exit == 0
			&& regex::matches(R"(~^EU\s+1\s+21$~m)", grouped.output) && regex::matches(R"(~^US\s+2\s+100$~m)", grouped.output),
			grouped.all());
		const programAnswer both = test.ft({"table", "--sum", "qty*unit_price,qty", "lines.csv"});
		test.check("table sums a product beside a column and counts the rows it could not multiply", both.exit == 0
			&& both.says("sum of qty*unit_price, qty over 4 rows: 127, 6")
			&& both.says("note: qty*unit_price: 1 of 4 cells are not numbers"), both.all());
	}

	// 3 1 2 10 sorted is 1 2 3 10: p90 interpolates to 7.9, its nearest rank is ceil(0.9 * 4) = 4, so 10.
	void percentiles(testCase& test) {
		test.write("nums.txt", "3\n1\n2\n10\n");
		const programAnswer linear = test.ft({"stats", "--stats", "p90", "nums.txt"});
		test.check("stats says its percentiles interpolate linearly", linear.says("note: percentiles interpolate linearly"),
			linear.output);
		const programAnswer nearest = test.ft({"stats", "--stats", "p90,p50", "--method", "nearest", "nums.txt"});
		test.check("stats --method nearest takes the nearest rank and says so",
			regex::matches(R"(~^p90\s+10$~m)", nearest.output) && regex::matches(R"(~^p50\s+2$~m)", nearest.output)
			&& nearest.says("note: percentiles by nearest rank"), nearest.all());
		const programAnswer plain = test.ft({"stats", "nums.txt"});
		test.check("stats with no percentile asked for names no method", plain.exit == 0 && !plain.says("percentile"),
			plain.output);
		const programAnswer refused = test.ft({"stats", "--stats", "p90", "--method", "mode", "nums.txt"});
		test.check("stats refuses an unknown percentile method", refused.exit == 1 && refused.complains("linear or nearest"),
			refused.errors);
	}

	void tallyByValue(testCase& test) {
		test.write("codes.log", "500\n404\n200\n1000\n404\n");
		const programAnswer run = test.ft({"tally", "--sort", "value", "codes.log"});
		test.check("tally sort=value orders numbers by size", run.exit == 0
			&& regex::matches(R"(~200.*\n.*404.*\n.*500.*\n.*1000~)", run.output), run.all());
	}

	const testGroup GROUP("unit", {{"table by groups", groups}, {"table sums of products", products},
		{"percentile methods of stats", percentiles}, {"tally sorted by value", tallyByValue}});
}
