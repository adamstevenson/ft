// ft_batch given its files as JSON text that names one of them twice: no list of edits is lost without a word.
#include "batchCalls.h"

namespace {
	using batchCalls::batchIn;
	using batchCalls::replacing;

	std::string edits(const std::string& anchor, const std::string& with) {
		return Json::list({replacing(anchor, with)}).plain();
	}

	void inOneText(testCase& test) {
		test.write("a.txt", "one\ntwo\n");
		const std::string files = "{\"a.txt\": " + edits("one", "ONE") + ", \"a.txt\": " + edits("two", "TWO") + "}";
		const mcpClient::reply answer = batchIn(test.folder(), Json::object({{"files", files}}));
		test.check("a map that gives a file twice is refused", answer.isError, answer.text);
		test.same("and nothing is written", test.read("a.txt"), "one\ntwo\n");
	}

	void runTogether(testCase& test) {
		test.write("a.txt", "one\ntwo\n");
		test.write("b.txt", "three\n");
		const std::string joined = edits("one", "ONE") + ", \"b.txt\": " + edits("three", "THREE") + ", \"a.txt\": "
			+ edits("two", "TWO");
		const mcpClient::reply answer = batchIn(test.folder(), Json::object({{"a.txt", joined}}));
		test.check("so are files run together with one of them twice", answer.isError, answer.text);
		test.same("and the file keeps its text", test.read("a.txt"), "one\ntwo\n");
		test.same("as the other does", test.read("b.txt"), "three\n");
	}

	const testGroup GROUP("mcp", {{"a file twice in one JSON text", inOneText},
		{"a file twice run together", runTogether}});
}
