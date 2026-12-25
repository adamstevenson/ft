// Answers about JSON documents and comparisons that were once wrong.
#include "testCase.h"

namespace {
	const std::string BIG_NUMBERS =
		R"({"a":1e400,"b":[18446744073709551615,18446744073709551614,5],"c":-123456789012345678901234567890})";

	void keysWithDollars(testCase& test) {
		test.write("dollars.json", R"([{"$id":1,"id":5,"$defs":{"a":{"$ref":"#/b"}},"$":{"k":7}},{"$id":2,"id":6}])");
		const std::vector<std::pair<std::string, std::string>> values = {{"$[0].id", "5"}, {"$[0].$id", "1"},
			{"[0].$defs.a.$ref", "\"#/b\""}, {"[0][\"$\"].k", "7"}};
		for(const auto& [path, value] : values) {
			test.answers("the path " + path, test.ft({"json", "--path", path, "dollars.json"}), 0, "\n" + value + "\n");
		}
		test.answers("a key that starts with $ is picked", test.ft({"json", "--pick", "$id", "dollars.json"}), 0,
			"[0].$id = 1");
		test.answers("and filtered by", test.ft({"json", "--where", "$id=2", "dollars.json"}), 0,
			"1 of 2 values has $id=2");
		test.write("schema.json", R"({"$defs":{"a":1},"$":{"k":7}})");
		test.answers("a path may start with such a key", test.ft({"json", "--path", "$defs.a", "schema.json"}), 0,
			"number\n1\n");
		test.answers("a key named $ is printed as a path that reads it", test.ft({"json", "--path", "..k", "schema.json"}), 0,
			R"(["$"].k = 7)");
		test.answers("$ alone names no part", test.ft({"json", "--path", "$", "schema.json"}), 1,
			"the path '$' names no part");
	}

	void numbersPastTheirTypes(testCase& test) {
		test.write("big.json", BIG_NUMBERS);
		test.answers("a number past a double or a long long is handed on as written",
			test.ft({"json", "--path", "..a", "big.json"}), 0, "a = 1e400");
		test.answers("with the values beside it",
			test.ft({"json", "--stdin", "--path", "[*]"}, {.input = "[" + BIG_NUMBERS + "]"}), 0, "[0] = " + BIG_NUMBERS + "\n");
		const programAnswer shape = test.ft({"json", "big.json"});
		test.answers("it is a number", shape, 0, "b: array of 3 numbers");
		test.answers("and stands in a range", shape, 0, "[*]: number 5 to 18446744073709551615");
		test.answers("ordered by all its digits below zero too",
			test.ft({"json", "--stdin"}, {.input = "[-18446744073709551615,-18446744073709551614,-18446744073709551616]"}), 0,
			"number -18446744073709551616 to -18446744073709551614");
		test.write("big.jsonl", BIG_NUMBERS + "\n");
		test.answers("a table shows it as written", test.ft({"table", "--columns", "a,b", "big.jsonl"}), 0,
			"1e400  [18446744073709551615,18446744");
	}

	void changedNumbers(testCase& test) {
		test.write("one.json", R"({"id":12345678901234567890,"far":1e400})");
		const std::vector<std::pair<std::string, std::string>> changes = {
			{R"(id: 12345678901234567890 -> "12345678901234567890")", R"({"id":"12345678901234567890","far":1e400})"},
			{"id: 12345678901234567890 -> 12345678901234567891", R"({"id":12345678901234567891,"far":1e400})"},
			{"far: 1e400 -> 1e401", R"({"id":12345678901234567890,"far":1e401})"},
			{"far: 1e400 -> null", R"({"id":12345678901234567890,"far":null})"},
			{R"(far: 1e400 -> "1e400")", R"({"id":12345678901234567890,"far":"1e400"})"},
		};
		for(const auto& [change, other] : changes) {
			test.write("other.json", other);
			test.answers("diff tells " + change, test.ft({"diff", "one.json", "other.json"}), 0, "changed " + change + "\n");
		}
		test.write("other.json", "{\n  \"far\": 1e400,\n  \"id\": 12345678901234567890\n}\n");
		test.answers("and that only the form differs", test.ft({"diff", "one.json", "other.json"}), 0,
			"hold the same JSON data");
		test.write("long1.json", R"({"rate":0.12345678901234567891})");
		test.write("long2.json", R"({"rate":0.12345678901234567892})");
		test.answers("decimals longer than a double", test.ft({"diff", "long1.json", "long2.json"}), 0,
			"0.12345678901234567892");
	}

	void pickedValues(testCase& test) {
		test.write("data.json", R"({"items":[{"a \"b\"":1,"n":"1,500","x":3},{"n":"soon","x":4}]})");
		test.answers("a path as ft prints it is read", test.ft({"json", "--path", R"(items[0]["a \"b\""])", "data.json"}), 0,
			"number");
		test.answers("json where reads numbers as table does",
			test.ft({"json", "--path", "items[*]", "--where", "n>1000", "--pick", R"(["a \"b\""])", "data.json"}), 0,
			R"(items[0]["a \"b\""] = 1)");
		test.answers("json where says which values are no number",
			test.ft({"json", "--path", "items[*]", "--where", "n>1000", "data.json"}), 0,
			"note: n>1000: 1 value is not a number, so it does not hold there");
		test.answers("several keys are picked as one object a line",
			test.ft({"json", "--path", "items", "--pick", "n,x", "data.json"}), 0, R"(items[1] = {"n":"soon","x":4})");
		test.write("list.json", R"([{"id":1,"on":true},{"id":2,"on":false}])");
		test.answers("where without a path reads a document that is a list",
			test.ft({"json", "--where", "on=true", "list.json"}), 0, "[*]: 1 of 2 values has on=true");
		test.answers("of any other its lists are named", test.ft({"json", "--where", "x>3", "data.json"}), 1,
			"give path too, as in path=\"items[*]\"; the lists at the document's top: items");
	}

	void comparisons(testCase& test) {
		for(const std::string side : {"before", "after"}) test.write(side + "/same", "x");
		test.makeFolder("before/empty");
		test.answers("an empty folder on one side", test.ft({"diff", "before", "after"}), 0, "empty/ (0 files)");
		programAnswer::of({"rmdir", "before/empty"});
		test.write("before/.git/HEAD", "one");
		test.answers(".git is left out aloud", test.ft({"diff", "before", "after"}), 2, ".git was not compared");
		test.write("ends1", "a\r\nb\nc\n");
		test.write("ends2", "a\nb\r\nc\n");
		test.answers("line endings that changed places", test.ft({"diff", "ends1", "ends2"}), 0,
			"CRLF vs LF at the end of 2 lines");
		test.write("dotted1.json", R"({"a.b":1,"a":{"b":2}})");
		test.write("dotted2.json", R"({"a.b":3,"a":{"b":2}})");
		test.answers("a key with a dot is no path", test.ft({"diff", "dotted1.json", "dotted2.json"}), 0, R"(["a.b"])");
	}

	void keysNotThere(testCase& test) {
		test.write("rows.json", R"({"a":[{"x":1},{"x":2,"y":3}]})");
		const auto picked = [&](const std::string& keys) {
			return test.ft({"json", "--path", "a", "--pick", keys, "rows.json"});
		};
		test.answers("a key no value has is no result", picked("zz"), 2,
			"a[*]: 2 values, none with zz: no key \"zz\" in a[0]; its keys: x");
		test.answers("nor are several", picked("zz,yy"), 2, "none with zz or yy");
		test.answers("one beside a key they have is said", picked("x,zz"), 0,
			"note: no value has zz: no key \"zz\" in a[0]");
		test.answers("and one that some have", picked("y"), 0, "a[1].y = 3\nnote: 1 of 2 values has no y");
		const programAnswer all = picked("x");
		test.check("and nothing of a key they all have", all.exit == 0 && all.notes().empty(), all.all());
	}

	void picksWithCommas(testCase& test) {
		test.write("commas.json", R"([{"x,y":1,"b":2,"q\"r,s":3}])");
		for(const std::string& picks : Strings{R"(["x,y"],b)", R"(b,["x,y"])", "[\"x,y\"]\nb"}) {
			const programAnswer answer = test.ft({"json", "--pick", picks, "commas.json"});
			test.check("a comma in quotes parts no picks in " + picks, answer.exit == 0 && answer.says(":1")
				&& answer.says(R"("b":2)") && answer.notes().empty(), answer.all());
		}
		test.answers("nor one after an escaped quote",
			test.ft({"json", "--pick", R"(["q\"r,s"],b)", "commas.json"}), 0, ":3");
	}

	void placesOfErrors(testCase& test) {
		const auto report = [&](const std::string& json) { return test.ft({"json", "--stdin"}, {.input = json}); };
		test.answers("a column counts characters", report("{\"a\":1,\n\"néé\": é x}"), 2,
			"line 2, column 8: expected a value, found 'é'\n    1 | {\"a\":1,\n    2 | \"néé\": é x}\n"
			"               ^\n");
		test.answers("a character is named whole", report("{“a”: 1}"), 2,
			"column 2: expected a \"quoted\" key, found '“'");
		test.answers("a control character is named by its number", report("[\x01]"), 2, R"(found '\x01')");
		test.answers("and a byte that is none", report("[\xFF]"), 2, R"(found '\xFF')");
		const programAnswer cut = report("[\"" + text::repeat("é", 99) + "\" x]");
		test.answers("a long line is cut between characters", cut, 2, "column 104: ");
		test.check("and shows none that is broken", cut.says("…éé") && !cut.says("\xEF\xBF\xBD"), cut.all());
	}

	// Each took time by the square of the levels.
	void searchesInDeepDocuments(testCase& test) {
		constexpr std::size_t LEVELS = 4999;
		const std::string deep = text::repeat("{\"a\":", LEVELS) + "1" + std::string(LEVELS, '}');
		const programOptions given = {.input = deep, .processorLimit = 8};
		const programAnswer once = test.ft({"json", "--stdin", "--path", "..a"}, given);
		test.answers("every level of a deep document", once, 0,
			"..a: 4999 values (4998 object, 1 number)\na =\n{\n    \"a\": {\n");
		test.answers("is cut after 200 lines", once, 0, "… 9797 more lines; narrow the path\n");
		test.answers("two searches in a row", test.ft({"json", "--stdin", "--path", "..a..a"}, given), 0,
			"..a..a: 4998 values (4997 object, 1 number)");
		const programOptions branches = {.input = R"({"a":[{"b":1},{"a":{"b":2}}],"ab":{"a":{"b":3}}})"};
		test.answers("which find in every branch", test.ft({"json", "--stdin", "--path", "..a..b"}, branches), 0,
			"a[0].b = 1\na[1].a.b = 2\nab.a.b = 3");
	}

	const testGroup GROUP("data", {{"keys with dollars", keysWithDollars},
		{"numbers past their types", numbersPastTheirTypes}, {"changed numbers", changedNumbers},
		{"picked values", pickedValues}, {"comparisons", comparisons}, {"keys not there", keysNotThere},
		{"picks with commas", picksWithCommas}, {"places of errors", placesOfErrors},
		{"searches in deep documents", searchesInDeepDocuments, company::none}});
}
