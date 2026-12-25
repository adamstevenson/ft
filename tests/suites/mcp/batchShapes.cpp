// The shapes in which models hand ft_batch its map of files: under another key, as JSON text, or with something beside
// it.
#include "batchCalls.h"

namespace {
	using batchCalls::batch;
	using batchCalls::batchIn;
	using batchCalls::deleting;
	using batchCalls::replacing;
	using mcpSuite::callTool;
	using reply = mcpClient::reply;

	Json only(const std::string& file, const Json& operation) {
		return Json::object({{file, Json::list({operation})}});
	}

	void underAnotherKey(testCase& test) {
		// Under a "files" key, as an object or a JSON string (Haiku's shape).
		test.write("wrap1.txt", "one\ntwo\n");
		reply run = callTool("ft_batch", Json::object({{"files", only(test.pathOf("wrap1.txt"), replacing("two", "TWO"))}}));
		test.check("ft_batch accepts the map under a files key",
			!run.isError && test.read("wrap1.txt") == "one\nTWO\n", run.text);
		test.write("wrap2.txt", "one\ntwo\n");
		run = batchIn(test.folder(), Json::object({{"files", only("wrap2.txt", replacing("one", "ONE")).plain()}}));
		test.check("ft_batch accepts the map under files as a JSON string, with base",
			!run.isError && test.read("wrap2.txt") == "ONE\ntwo\n", run.text);
		run = callTool("ft_batch", Json::object({{"files", Json::list({replacing("x", "y")})}}));
		test.check("ft_batch refuses a files LIST with a message naming the map shape",
			run.isError && run.says("MAP keyed by file path"), run.text);

		// The same map under "paths", the file set's other name (Sonnet's shape).
		test.write("wrap3.txt", "one\ntwo\n");
		run = batchIn(test.folder(), Json::object({{"paths", only("wrap3.txt", replacing("two", "TWO")).plain()}}));
		test.check("ft_batch accepts the map under paths as a JSON string",
			!run.isError && test.read("wrap3.txt") == "one\nTWO\n", run.text);
		run = callTool("ft_batch", Json::object({{"paths", only(test.pathOf("wrap3.txt"), replacing("one", "ONE"))}}));
		test.check("ft_batch accepts the map under paths as an object",
			!run.isError && test.read("wrap3.txt") == "ONE\nTWO\n", run.text);
		run = batchIn(test.folder(), Json::object({{"changes", only("wrap3.txt", replacing("ONE", "x")).plain()}}));
		test.check("ft_batch takes the map from any other key that holds one",
			!run.isError && test.read("wrap3.txt") == "x\nTWO\n", run.text);
		run = callTool("ft_batch", Json::object({{"base", only(test.pathOf("wrap3.txt"), replacing("TWO", "y"))}}));
		test.check("from base too, where the paths are whole", !run.isError && test.read("wrap3.txt") == "x\ny\n", run.text);
	}

	void besideTheFiles(testCase& test) {
		const std::string& base = test.folder();
		test.write("wrap3.txt", "x\ny\n");
		reply run = batchIn(base, Json::object({{"scriptName", "x"}, {"wrap3.txt", Json::list({replacing("x", "z")})}}));
		test.check("a stray key with a plain value is left out, and that is said",
			!run.isError && test.read("wrap3.txt") == "z\ny\n"
			&& run.says("note: \"scriptName\" was left out: it holds no operations"), run.text);
		run = batchIn(base, Json::object({{"dry", true}, {"additionalProperties", "{}"},
			{"wrap3.txt", Json::list({deleting("y")})}}));
		test.check("an empty map beside the files is passed over", !run.isError, run.text);
		run = batchIn(base, Json::object({{"wrap3.txt", "x"}}));
		test.check("a file with a plain value is refused as a file",
			run.isError && run.says("\"wrap3.txt\" was read as a file path"), run.text);
		test.write("wrap4.txt", "four\n");
		run = batchIn(base, Json::object({{"wrap3.txt", Json::list()},
			{"wrap4.txt", Json::list({replacing("four", "FOUR")})}}));
		test.check("an empty list refuses its own file alone", !run.isError && test.read("wrap4.txt") == "FOUR\n"
			&& run.says("\"status\":\"failure\"") && run.says("its list of operations is empty"), run.text);
		run = batchIn(base, Json::object({{"wrap3.txt", R"([{"op": "replace", "anchor": "z", "with": "3"}],)"
			R"( "wrap4.txt": [{"op": "replace", "anchor": "FOUR", "with": "4"}])"}}));
		test.check("files run together in the string of one are taken apart",
			!run.isError && test.read("wrap3.txt") + test.read("wrap4.txt") == "3\ny\n4\n"
			&& run.says("went on after its list with wrap4.txt, each of which was read as a parameter of its own"), run.text);
		run = batchIn(base, Json::object({{"wrap3.txt", Json::list({deleting("y")})},
			{"files", only("wrap3.txt", deleting("3"))}}));
		test.check("a file given at the top and in a map with other edits loses neither unseen",
			run.isError && run.says("\"wrap3.txt\" is given twice"), run.text);
		run = batchIn(base, Json::object({{"wrap3.txt", R"([{"op": "replace", "anchor": "3", "with": "z"}],)"
			R"( "wrap4.txt">[{"op": "delete", "anchor": "4"}])"}}));
		test.check("and named as that where the string cannot be read",
			run.isError && run.says("the list in this string ends before \"wrap4.txt\""), run.text);
	}

	void deletesWithReplacement(testCase& test) {
		test.write("wrap3.txt", "3\ny\n");
		reply run = batchIn(test.folder(), only("wrap3.txt", deleting("y").with(Json::object({{"with", "Y"}}))));
		test.check("a delete with a replacement names the op that takes one",
			run.isError && run.says("op=replace puts"), run.text);
		run = batchIn(test.folder(), only("wrap3.txt", deleting("y").with(Json::object({{"with", ""}}))));
		test.check("one with an empty replacement deletes", !run.isError && test.read("wrap3.txt") == "3\n", run.text);
	}

	// Strict JSON forbids raw tabs and newlines inside a string; models paste them.
	void jsonTexts(testCase& test) {
		test.write("every.txt", "c b c\nd\n");
		reply run = batch(test.pathOf("every.txt"), R"([{"op": "replace", "anchor": "d", "with": "[\\\/]"}])");
		test.check("a slash typed \\/ after a backslash is told to be a plain slash",
			!run.isError && test.read("every.txt") == "c b c\n[\\/]\n"
			&& run.says(R"(which is 1 backslash and a slash, since \/ is a plain slash there;)"
				R"( for one backslash more write \\\\/)"),
			run.text);

		test.write("tabs.txt", "\tone\n\ttwo\n");
		run = callTool("ft_batch", Json::object({{"files", "{\"" + test.pathOf("tabs.txt")
			+ "\": [{\"op\": \"replace\", \"anchor\": \"\tone\", \"with\": \"\tONE\n\tone-b\"}]}"}}));
		test.check("ft_batch accepts raw tabs and newlines inside a JSON-string map under files",
			!run.isError && test.read("tabs.txt") == "\tONE\n\tone-b\n\ttwo\n", run.text);
		test.write("tabs2.txt", "\tone\n");
		run = batch(test.pathOf("tabs2.txt"), "[{\"op\": \"replace\", \"anchor\": \"\tone\", \"with\": \"\tTWO\"}]");
		test.check("ft_batch accepts raw tabs inside a JSON-string op list under a file key",
			!run.isError && test.read("tabs2.txt") == "\tTWO\n", run.text);
		run = callTool("ft_batch", Json::object({{"files", "{not json"}}));
		test.check("ft_batch names the JSON problem when a files string does not decode",
			run.isError && run.says("not valid JSON"), run.text);
		// The anchor's own quote is not escaped, so its string ends early.
		run = batch(test.pathOf("tabs2.txt"), "[{\"op\": \"delete\", \"anchor\": \"\ta \"quoted\" word\"}]");
		test.check("ft_batch shows where an op list stops being JSON, and how a quote and a backslash are written in it",
			run.isError
			&& run.says("found 'q', right after: [{\"op\": \"delete\", \"anchor\": \" a \"\n"
				R"(Inside a JSON string a quote of the text is written \" and a backslash of the text \\)"), run.text);
	}

	void longJsonTexts(testCase& test) {
		const std::string pasted = text::repeat("\tsome \\\"line\\\" of text\n", 4000);
		test.write("pasted.txt", "one\n");
		reply run = batch(test.pathOf("pasted.txt"), "[{\"op\":\"replace\",\"anchor\":\"one\",\"with\":\"" + pasted + "\"}]");
		test.check("ops as JSON text with raw tabs and line breaks are read, however long",
			!run.isError && test.read("pasted.txt") == text::replace("\\\"", "\"", pasted) + "\n", run.text);
		test.write("pasted.txt", "one\n");
		run = batch(test.pathOf("pasted.txt"), "[{\"op\":\"replace\",\"anchor\":\"one\",\"with\":\"a \\\nb\"}]");
		test.check("a raw line break behind a backslash is refused, not guessed at",
			run.isError && test.read("pasted.txt") == "one\n", run.text);
	}

	const testGroup GROUP("mcp", {{"a batch under another key", underAnotherKey},
		{"what stands beside its files", besideTheFiles},
		{"deletes with a replacement", deletesWithReplacement}, {"operations as JSON text", jsonTexts},
		{"long ones", longJsonTexts}});
}
