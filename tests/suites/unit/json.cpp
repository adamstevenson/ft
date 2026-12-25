// ft json: the shape of a document, one value of it, and where an invalid one breaks.
#include "recordMode.h"
#include "regex.h"
#include "testCase.h"

namespace {
	void writeApp(testCase& test) {
		const Json services = Json::list({Json::object({{"name", "web"}, {"port", 80}, {"enabled", true}}),
			Json::object({{"name", "db"}, {"port", 5432}})});
		const Json meta = Json::object({{"tags", Json::list({"a", "b"})}, {"owner", nullptr}});
		const Json app = Json::object({{"name", "app"}, {"version", 2}, {"services", services}, {"meta", meta}});
		test.write("app.json", app.encoded(Json::PRETTY).value_or(""));
	}

	void shape(testCase& test) {
		writeApp(test);
		const programAnswer run = test.ft({"json", "app.json"});
		test.check("json shows the shape: top-level type and key count first", run.exit == 0
			&& text::startsWith(run.output, "app.json: object, 4 keys"), run.all());
		test.check("json gives each key its type and a sample, and array lengths",
			regex::matches("~^  name: string \"app\"$~m", run.output)
			&& regex::matches("~^  services: array of 2 objects$~m", run.output), run.output);
		test.check("json merges the objects of an array into one key list",
			regex::matches("~^      port: number 80 to 5432$~m", run.output)
			&& regex::matches("~^      enabled: boolean true \\(in 1 of 2\\)$~m", run.output), run.output);
		const programAnswer shallow = test.ft({"json", "--depth", "1", "app.json"});
		test.check("json --depth stops the nesting", shallow.says("services: array of 2 objects") && !shallow.says("port"),
			shallow.output);
	}

	void paths(testCase& test) {
		writeApp(test);
		const programAnswer one = test.ft({"json", "--path", "services[1].name", "app.json"});
		test.check("json --path reads one value", one.exit == 0 && text::startsWith(one.output, "services[1].name: string")
			&& one.says("\"db\""), one.all());
		const recordedCall each = recordedCall::of(test, {"json", "--path", "services[*].port", "app.json"});
		test.check("json --path with [*] records each selected value on its own line", each.data == "80\n5432\n",
			each.printed);
		const programAnswer past = test.ft({"json", "--path", "services[5]", "app.json"});
		test.check("json --path past the end says how many items there are, exit 2", past.exit == 2
			&& past.says("services has 2 items"), past.all());
		const programAnswer misspelt = test.ft({"json", "--path", "meta.ownr", "app.json"});
		test.check("json --path to a missing key names the keys there are", misspelt.exit == 2
			&& misspelt.says("tags, owner"), misspelt.all());
	}

	void otherDocuments(testCase& test) {
		test.write("bad.json", "{\n  \"a\": 1\n  \"b\": 2\n}\n");
		const programAnswer bad = test.ft({"json", "bad.json"});
		test.check("json names the line and column of invalid JSON and shows the line", bad.exit == 2
			&& text::startsWith(bad.output, "bad.json is not valid JSON: line 3, column 3: expected , or } after a member")
			&& bad.says("\"b\": 2"), bad.all());
		const programAnswer trailing = test.ft({"json", "--stdin"}, {.input = "[1, 2,]"});
		test.check("json reads stdin and names a trailing comma", trailing.exit == 2 && trailing.says("trailing comma"),
			trailing.all());
		const programAnswer list = test.ft({"json", "--stdin"}, {.input = "[1, 2, 3]"});
		test.check("json reads a document from stdin", text::startsWith(list.output, "stdin: array of 3 numbers"),
			list.all());
		const programAnswer repeated = test.ft({"json", "--stdin"}, {.input = R"({"a": 1, "b": 1e400, "a": "last"})"});
		test.check("json takes the last value of a repeated key", repeated.says("a: string \"last\""), repeated.all());
	}

	const testGroup GROUP("unit", {{"json shape", shape}, {"json path", paths},
		{"json of other documents", otherDocuments}});
}
