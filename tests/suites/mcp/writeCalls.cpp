// ft_write, and the base that relative paths of the editors and readers resolve against.
#include "batchCalls.h"
#include "files.h"
#include "process.h"

namespace {
	using batchCalls::batchIn;
	using batchCalls::replacing;
	using mcpSuite::callTool;
	using reply = mcpClient::reply;

	void newFiles(testCase& test) {
		if(process::find("php").empty()) return;
		const std::string path = test.pathOf("new.php");
		reply run = callTool("ft_write", Json::object({{"file", path}, {"content", "<?php\n$a = 1;\n"}}));
		test.check("ft_write creates a file", !run.isError && test.read("new.php") == "<?php\n$a = 1;\n", run.text);
		run = callTool("ft_write", Json::object({{"file", path}, {"content", "<?php\n$a = 2;\n"}}));
		test.check("ft_write refuses to overwrite without force", run.isError && run.says("exists"));
	}

	void invalidFiles(testCase& test) {
		const std::string broken = "{ \"a\": 1,, }";
		reply run = callTool("ft_write",
			Json::object({{"file", test.pathOf("wbad.json")}, {"content", broken}, {"allow_invalid", true}}));
		test.check("ft_write allow_invalid writes an unparseable file", !run.isError && files::exists("wbad.json"), run.text);
		run = callTool("ft_write", Json::object({{"file", test.pathOf("wbad2.json")}, {"content", broken}}));
		test.check("ft_write without allow_invalid refuses to create an unparseable file",
			run.isError && !files::exists("wbad2.json"), run.text);
	}

	void finalNewlines(testCase& test) {
		reply run = callTool("ft_write",
			Json::object({{"file", test.pathOf("raw.txt")}, {"content", "one\ntwo"}, {"no_final_newline", true}}));
		test.check("ft_write no_final_newline keeps a missing final newline",
			!run.isError && test.read("raw.txt") == "one\ntwo", run.text);
		test.check("and says that the file ends without one", run.says("no newline after its last line"), run.text);
		run = callTool("ft_write",
			Json::object({{"file", test.pathOf("rawEnded.txt")}, {"content", "one\ntwo\n"}, {"no_final_newline", true}}));
		test.check("ft_write no_final_newline of content that ends with a newline has nothing to say",
			!run.says("note:"), run.text);
		run = callTool("ft_write", Json::object({{"file", test.pathOf("cooked.txt")}, {"content", "one\ntwo"}}));
		test.check("ft_write without it adds the final newline",
			!run.isError && test.read("cooked.txt") == "one\ntwo\n", run.text);
	}

	void relativePaths(testCase& test) {
		if(process::find("php").empty()) return;
		// Another folder than the one the server runs in.
		const std::string base = test.newFolder();
		const std::string path = base + "/sub/b.php";
		test.write(path, "<?php\n$v = 1;\n");
		reply run = batchIn(base, Json::object({{"sub/b.php", Json::list({replacing("$v = 1;", "$v = 2;")})}}));
		test.check("ft_batch base resolves a relative edit path",
			!run.isError && text::contains(test.read(path), "$v = 2;"), run.text);
		run = callTool("ft_write", Json::object({{"base", base}, {"file", "made.txt"}, {"content", "hi\n"}}));
		test.check("ft_write base resolves a relative new-file path",
			!run.isError && test.read(base + "/made.txt") == "hi\n", run.text);
		run = callTool("ft_show", Json::object({{"base", base}, {"file", "sub/b.php"}}));
		test.check("ft_show base resolves a relative path",
			!run.isError && run.says("sub/b.php: lines 1-2 of 2 (end of file)"), run.text);
		run = batchIn(base, Json::object({{path, Json::list({replacing("$v = 2;", "$v = 3;")})}}));
		test.check("an absolute path ignores base", !run.isError && text::contains(test.read(path), "$v = 3;"), run.text);
	}

	const testGroup GROUP("mcp", {{"files written", newFiles}, {"files that do not parse", invalidFiles},
		{"files without a final newline", finalNewlines}, {"paths relative to a base", relativePaths}});
}
