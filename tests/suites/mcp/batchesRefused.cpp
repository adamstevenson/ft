// What ft_batch says of a call it refuses, in whole or in part, and of what it passed over in one: enough that nothing
// is lost when the call is sent again.
#include "batchCalls.h"
#include "regex.h"

namespace {
	using batchCalls::batchIn;
	using batchCalls::deleting;
	using batchCalls::replacing;
	using reply = mcpClient::reply;

	constexpr std::size_t MOST_BYTES = 40500;
	const std::string CONTENT = "one\ntwo\n";
	const std::string EDITED = "ONE\ntwo\n";
	const std::string NOTHING_WRITTEN = " — nothing was written to any file";
	const Json FIRST_LINE = Json::list({replacing("one", "ONE")});
	// An operation that does not say which it is.
	const Json WITHOUT_OP = Json::object({{"anchor", "one"}, {"with", "ONE"}});

	Json only(const std::string& name, const Json& value) {
		return Json::object({{name, value}});
	}

	Json firstLineWith(const Json& fields) {
		return Json::list({replacing("one", "ONE").with(fields)});
	}

	Json reportIn(const reply& run) {
		for(const std::string& line : text::split("\n", run.text)) {
			if(text::startsWith(line, "{")) return Json::parse(line).value;
		}
		return {};
	}

	void nothingWritten(testCase& test) {
		test.write("a.txt", CONTENT);
		test.write("b.txt", CONTENT);
		const std::vector<std::pair<std::string, Json>> malformed = {
			{"an unknown op", only("b.txt", Json::list({Json::object({{"op", "rename"}, {"anchor", "one"}})}))},
			{"no anchor", only("b.txt", Json::list({Json::object({{"op", "delete"}})}))},
			{"a switch that is neither", only("b.txt", firstLineWith(only("all", "each")))},
			{"an operation that is none", only("b.txt", Json::list({5}))},
			{"a file with a plain value", only("b.txt", "x")},
			{"a list that is no JSON", only("b.txt", "[{\"op\": \"delete\", \"anchor\": \"a \"quoted\" word\"}]")},
			{"a flat edit without a file", only("edits", FIRST_LINE)},
			{"flat edits that are none", only("edits", "x")},
		};
		for(const auto& [what, given] : malformed) {
			const reply run = batchIn(test.folder(), only("a.txt", FIRST_LINE).with(given));
			test.check(what + " in one file is refused, saying that no other was written", run.isError
				&& text::endsWith(run.text, NOTHING_WRITTEN) && test.read("a.txt") == CONTENT
				&& test.read("b.txt") == CONTENT, run.text);
		}
		const reply run = batchIn(test.folder(),
			Json::object({{"a.txt", FIRST_LINE}, {"b.txt", firstLineWith(only("file", "a.txt"))}}));
		test.check("a refusal that says so already does not say it twice", run.isError
			&& text::countOf(run.text, "nothing was written") == 1 && test.read("a.txt") == CONTENT, run.text);
	}

	void operationsUnderBase(testCase& test) {
		test.write("a.txt", CONTENT);
		test.write("base", CONTENT);
		const std::string whole = test.pathOf("a.txt");
		for(const Json& given : {FIRST_LINE, FIRST_LINE.items()[0], WITHOUT_OP}) {
			const reply run = mcpSuite::callTool("ft_batch", Json::object({{"base", given}, {whole, FIRST_LINE}}));
			test.check("operations under base are not dropped without a word", run.isError
				&& run.says("a file of that name is given as ./base") && test.read("a.txt") == CONTENT, run.text);
		}
		const reply run = batchIn(test.folder(), only("./base", FIRST_LINE));
		test.check("and that name reaches the file", !run.isError && test.read("base") == EDITED, run.text);
	}

	void unknownFields(testCase& test) {
		const auto answerTo = [&](const Json& fields) {
			test.write("a.txt", CONTENT);
			return batchIn(test.folder(), only("a.txt", firstLineWith(fields)));
		};
		reply run = answerTo(only("flags", "i"));
		test.check("a field that no edit has is named", !run.isError && test.read("a.txt") == EDITED
			&& run.says("\nnote: a.txt edit #1: flags is no field of an edit and was not used"), run.text);
		run = answerTo(Json::object({{"flags", "i"}, {"count", 1}}));
		test.check("several are named in one note", !run.isError
			&& run.says("\nnote: a.txt edit #1: flags, count are no fields of an edit and were not used"), run.text);
		run = answerTo(Json::object({{"flags", nullptr}, {"start", nullptr}, {"dry", false}, {"dry_run", 0}}));
		test.check("null and a switch that is off are not", !run.isError && test.read("a.txt") == EDITED
			&& !run.says("no field"), run.text);

		test.write("a.txt", CONTENT);
		const Json numbered = only("id", 1);
		run = batchIn(test.folder(),
			only("a.txt", Json::list({replacing("one", "ONE").with(numbered), replacing("two", "TWO").with(numbered)})));
		test.check("edits with the same field share a note", !run.isError
			&& run.says("\nnote: a.txt edit #1, a.txt edit #2: id is no field of an edit and was not used")
			&& text::countOf(run.text, "no field") == 1, run.text);
	}

	void emptyBesideEdits(testCase& test) {
		const Json flat = Json::list({replacing("one", "ONE").with(only("file", "a.txt"))});
		const std::vector<Json> calls = {Json::object({{"a.txt", Json::list()}, {"edits", flat}}),
			Json::object({{"./a.txt", Json::list()}, {"a.txt", FIRST_LINE}}),
			Json::object({{"a.txt", FIRST_LINE}, {test.pathOf("a.txt"), Json::list()}})};
		for(const Json& call : calls) {
			test.write("a.txt", CONTENT);
			const reply run = batchIn(test.folder(), call);
			test.check("a file edited elsewhere in the call is not refused for an empty list", !run.isError
				&& test.read("a.txt") == EDITED && reportIn(run)["status"] == Json("success"), run.text);
		}
		test.write("a.txt", CONTENT);
		test.write("b.txt", CONTENT);
		const reply run = batchIn(test.folder(), Json::object({{"b.txt", Json::list()}, {"edits", flat}}));
		test.check("one that is not still is", !run.isError && test.read("a.txt") == EDITED
			&& text::startsWith(run.text, "REFUSED IN PART: NOTHING was written to " + test.pathOf("b.txt") + "; ")
			&& run.says("its list of operations is empty"), run.text);
	}

	void unchangedFiles(testCase& test) {
		for(const std::string name : {"a.txt", "b.txt", "c.txt"}) test.write(name, CONTENT);
		const Json same = Json::list({replacing("one", "one")});
		const Json missing = Json::list({replacing("nowhere", "x")});
		reply run = batchIn(test.folder(), Json::object({{"a.txt", FIRST_LINE}, {"b.txt", same}, {"c.txt", missing}}));
		test.check("a file that did not change is not counted as written", !run.isError
			&& text::contains(run.text.substr(0, run.text.find('\n')),
				"with all its edits. 1 file written; " + test.pathOf("b.txt") + " unchanged:"), run.text);
		test.check("the JSON lists it as before", reportIn(run)["written"].size() == 2, run.text);

		run = batchIn(test.folder(), Json::object({{"b.txt", same}, {"c.txt", missing}}));
		test.check("a batch that changed no file and refused one is an error", run.isError
			&& text::startsWith(run.text, "{\"status\":\"failure\"") && reportIn(run)["written"].size() == 1, run.text);
	}

	void withoutOp(testCase& test) {
		test.write("a.txt", CONTENT);
		const std::vector<Json> calls = {only("a.txt", WITHOUT_OP), only("a.txt", WITHOUT_OP.plain()),
			only("a.txt", Json::list({WITHOUT_OP})), only("files", only("a.txt", WITHOUT_OP)),
			only("edits", WITHOUT_OP.with(only("file", "a.txt")))};
		for(const Json& call : calls) {
			const reply run = batchIn(test.folder(), call);
			test.check("an operation without its op is told what it lacks", run.isError
				&& run.says("a.txt edit #1 needs an 'op', replace or delete") && test.read("a.txt") == CONTENT, run.text);
		}
	}

	void controlsAmongFiles(testCase& test) {
		test.write("a.txt", CONTENT);
		for(const auto& [name, value] : std::vector<std::pair<std::string, Json>>{{"dry", true}, {"base", "/tmp"}}) {
			const reply run = batchIn(test.folder(),
				only("files", Json::object({{name, value}, {"a.txt", FIRST_LINE}, {"b.txt", 5}})));
			test.check(name + " inside the map of files is told to go beside them", run.isError
				&& run.says("\"" + name + "\" inside it goes beside the files") && test.read("a.txt") == CONTENT, run.text);
		}
		const reply run = batchIn(test.folder(), only("files", Json::object({{"a.txt", FIRST_LINE}, {"b.txt", 5}})));
		test.check("a file there without operations is named", run.isError
			&& run.says("\"b.txt\" inside it holds no list of operations") && test.read("a.txt") == CONTENT, run.text);
	}

	// So many lines, each there twice and full of quotes, which JSON writes longer.
	void writeTwice(testCase& test, int lines) {
		std::string content;
		for(int number = 1; number <= lines; number++) {
			content += text::repeat("line " + std::to_string(number) + text::repeat(" \"quoted\"", 12) + "\n", 2);
		}
		test.write("many.txt", content);
	}

	void manyFailures(testCase& test) {
		constexpr int EDITS = 200;
		writeTwice(test, EDITS);
		Json edits = Json::list();
		for(int number = 1; number <= EDITS; number++) {
			edits.push(deleting("line " + std::to_string(number) + text::repeat(" \"quoted\"", 12)));
		}
		test.write("a.txt", CONTENT);
		const std::vector<Json> calls = {only("many.txt", edits),
			Json::object({{"many.txt", edits}, {"a.txt", FIRST_LINE}})};
		for(const Json& call : calls) {
			const reply run = batchIn(test.folder(), call);
			const std::string reason = reportIn(run)["failed"].at(0)["reason"].text();
			const long long shown = text::countOf(reason, " anchor matches 2 sites");
			test.check("the failures of one file are cut to what a reply holds", run.text.size() <= MOST_BYTES
				&& shown >= 20 && shown < EDITS, std::to_string(run.text.size()) + " bytes, " + std::to_string(shown)
				+ " shown: " + text::part(run.text, -700));
			test.check("at the end of a line, with how many are left out", regex::matches(
				"~(?:\\.\\.\\.'|line number>:|line \\d+)\\n  … " + std::to_string(EDITS - shown) + " more failures are not shown$~",
				reason), text::part(reason, -700));
		}
		test.same("and the other file is written", test.read("a.txt"), EDITED);
	}

	const testGroup GROUP("mcp", {{"a malformed edit beside others", nothingWritten},
		{"operations under base", operationsUnderBase}, {"fields that no edit has", unknownFields},
		{"an empty list beside edits of its file", emptyBesideEdits},
		{"files a refused batch left unchanged", unchangedFiles}, {"an operation without its op", withoutOp},
		{"parameters among the files", controlsAmongFiles}, {"more failures than a reply holds", manyFailures}});
}
