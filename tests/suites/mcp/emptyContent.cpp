// ft_write with an empty content, which makes an empty file and never empties one.
#include "files.h"
#include "mcpSuite.h"

namespace {
	using mcpSuite::callTool;
	using reply = mcpClient::reply;

	void emptyContent(testCase& test) {
		const std::string path = test.pathOf("package/__init__.py");
		test.makeFolder("package");
		const reply made = callTool("ft_write", Json::object({{"file", path}, {"content", ""}}));
		test.check("an empty content makes an empty file", !made.isError && files::isFile(path) && files::size(path) == 0,
			made.text);
		test.check("with nothing to say on its last line", !made.says("note:"), made.text);
		const reply again = callTool("ft_write", Json::object({{"file", path}, {"content", ""}}));
		test.check("and leaves an empty one as it is", !again.isError && files::size(path) == 0, again.text);

		test.write("full.txt", "one\n");
		const reply refused = callTool("ft_write",
			Json::object({{"file", test.pathOf("full.txt")}, {"content", ""}, {"force", true}}));
		test.check("a file with content is not emptied", refused.isError && refused.says("content is empty")
			&& !refused.says("stdin") && test.read("full.txt") == "one\n", refused.text);
	}

	void emptyInput(testCase& test) {
		test.answers("on the command line an empty stdin is no content", test.ft({"write", "none.txt"}), 1,
			"no content on stdin");
		test.check("and makes no file", !files::exists("none.txt"));
	}
}

const testGroup GROUP("mcp", {{"empty content", emptyContent}, {"empty stdin", emptyInput}});
