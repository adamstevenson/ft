// --records: the JSON object ft-mcp reads in place of the text a search prints.
#include "testCase.h"

namespace {
	void searchRecords(testCase& test) {
		test.write("records.txt", "a1\nb2\na3\na4\n");
		const std::string path = test.pathOf("records.txt");
		const programAnswer printed = test.ft({"grep", "--limit", "2", "a", path});
		const programAnswer answer = test.ft({"--records", "grep", "--limit", "2", "a", path});
		const Json record = answer.json();
		test.check("--records prints one JSON object whose output is the text the command prints", record["exit"] == Json(0)
			&& record["output"] == Json(printed.output), answer.all());
		const Json& notes = record["notes"];
		test.check("--records data is the matching lines alone, and the cap note goes to notes",
			record["data"] == Json("a1\na3\n") && notes.size() == 1
			&& text::contains(notes.at(0).textView(), "capped at 2"), answer.output);
		test.check("--records lists the files the rows name, once each", record["files"] == Json(Strings{path}),
			answer.output);
	}

	struct recordedSearch {
		Strings search;
		std::string data;
		// What its output holds.
		std::string words;
		std::string input = "";
	};

	void checkRecord(testCase& test, const std::string& label, const recordedSearch& given) {
		test.write("records.txt", "a1\nb2\na3\na4\n");
		Strings arguments = {"--records", "grep"};
		arguments.insert(arguments.end(), given.search.begin(), given.search.end());
		arguments.push_back("records.txt");
		const programAnswer answer = test.ft(arguments, {.input = given.input});
		const Json record = answer.json();
		test.check(label, record["data"] == Json(given.data) && text::contains(record["output"].textView(), given.words),
			answer.all());
	}

	void dataAlone(testCase& test) {
		checkRecord(test, "--records keeps the # pattern labels in the output but out of the data",
			{.search = {"--queries"}, .data = "a1\nb2\n", .words = "# a1\n", .input = "a1\nb2\n"});
		checkRecord(test, "--records data under -o is the matched text alone",
			{.search = {"-o", "[ab]\\d"}, .data = "a1\nb2\na3\na4\n", .words = "\n2:b2\n"});
		checkRecord(test, "grep -o prints a pattern's first capture group, as tally and stats read a match",
			{.search = {"-o", "[ab](\\d)"}, .data = "1\n2\n3\n4\n", .words = "\n2:2\n"});
		checkRecord(test, "--records data under -C is the matching line, not its context",
			{.search = {"-C", "1", "b2"}, .data = "b2\n", .words = "\n1-a1"});
	}

	void withoutData(testCase& test) {
		test.write("records.txt", "a1\nb2\na3\na4\n");
		const programAnswer none = test.ft({"--records", "grep", "zzz", "records.txt"});
		const Json record = none.json();
		test.check("--records reports a search that finds nothing with exit 2 and empty data", none.exit == 2
			&& record["exit"] == Json(2) && record["data"] == Json(""), none.all());
		const programAnswer refused = test.ft({"--records", "schema"});
		test.check("--records refuses a command that has no record mode",
			refused.exit == 1 && refused.complains("record mode"), refused.all());
	}

	const testGroup GROUP("unit", {{"records of a search", searchRecords}, {"records hold the data alone", dataAlone},
		{"records without data", withoutData}});
}
