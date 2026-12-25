// The readers of code: ft_show, ft_grep, ft_outline and ft_def on lines, declarations and blocks.
#include "mcpCalls.h"
#include "regex.h"

namespace {
	using mcpSuite::callTool;
	using reply = mcpClient::reply;

	void shownFiles(testCase& test) {
		const std::string path = test.pathOf("s.php");
		test.write("s.php", "<?php\nfunction alpha() {\n\treturn 1;\n}\n");
		reply run = callTool("ft_show", Json::object({{"file", path}}));
		test.check("ft_show plain read returns the content",
			!run.isError && run.says("return 1;") && !run.says("map:"), run.text);
		const Json mapCall = Json::object({{"file", path}, {"map", true}});
		run = callTool("ft_show", mapCall);
		test.check("ft_show map=true returns the file map with declarations and no content",
			!run.isError && run.says("function alpha")
			&& !run.says("return 1;") && run.says("note: map: declarations only"), run.text);
		const Strings texts = mcpCalls::sessionTexts({{"ft_show", mapCall}, {"ft_show", mapCall}});
		test.check("a session is told once what a map leaves out",
			texts.size() == 2 && text::contains(texts[0], "note: map:") && !text::contains(texts[1], "note: map:"),
			Json(texts).plain());
		run = callTool("ft_show", Json::object({{"file", path}, {"start", 2}, {"end", 3}}));
		test.check("ft_show a line range returns those lines",
			!run.isError && run.says("return 1;") && !run.says("map:"), run.text);
		run = callTool("ft_outline", Json::object({{"file", path}}));
		test.check("ft_outline lists declarations", !run.isError && run.says("function alpha"), run.text);

		// Another folder than the one the server runs in.
		const std::string base = test.newFolder();
		test.write(base + "/rel.txt", "one\ntwo\n");
		run = callTool("ft_show", Json::object({{"file", "rel.txt"}, {"base", base}}));
		test.check("ft_show resolves a relative path against base", !run.isError && run.says("two"), run.text);
	}

	void declarationsAndBlocks(testCase& test) {
		const std::string path = test.pathOf("car2.php");
		test.write("car2.php", "<?php\nclass Cart {\n\tfunction total() {\n\t\t$t = 0;\n\t\treturn $t;\n\t}\n"
			"\tfunction name() {\n\t\treturn 'x';\n\t}\n}\n");
		reply run = callTool("ft_def", Json::object({{"name", "total"}, {"file", path}}));
		test.check("ft_def returns a named declaration body",
			!run.isError && run.says("return $t;") && !run.says("function name()"), run.text);
		run = callTool("ft_show", Json::object({{"file", path}, {"around", "/function name/"}}));
		test.check("ft_show around reads the enclosing block",
			!run.isError && run.says("return 'x';") && !run.says("return $t;"), run.text);
		run = callTool("ft_show", Json::object({{"file", path}, {"from", "/function total/"}, {"to", "/return \\$t;/"}}));
		test.check("ft_show from/to reads the inclusive span",
			!run.isError && run.says("function total()") && !run.says("function name()"), run.text);

		test.write("blk2.php", "<?php\nfunction one() {\n\t$k = 1;\n\treturn $k;\n}\n"
			"function two() {\n\t$k = 2;\n\treturn $k;\n}\n");
		run = callTool("ft_grep",
			Json::object({{"pattern", "\\$k = 1"}, {"files", Json::list({test.pathOf("blk2.php")})}, {"block", true}}));
		test.check("ft_grep block expands a match to its enclosing block",
			!run.isError && run.says("function one()") && !run.says("function two()"), run.text);
	}

	void searchedFiles(testCase& test) {
		test.write("s.php", "<?php\nfunction alpha() {\n\treturn 1;\n}\n");
		const Json files = Json::list({test.pathOf("s.php")});
		reply run = callTool("ft_grep", Json::object({{"pattern", "return"}, {"files", files}}));
		test.check("ft_grep finds matches", !run.isError && run.says("return 1;"), run.text);
		run = callTool("ft_grep", Json::object({{"files", files}, {"pattern", "function"}}));
		test.check("ft_grep prints a unique line bare, ready to paste as an anchor",
			!run.isError && regex::matches("~^\\d+:function alpha\\(\\) \\{$~m", run.text), run.text);
		run = callTool("ft_grep", Json::object({{"files", files}, {"matches", Json::list({"function", "return"})}}));
		test.check("ft_grep matches array resolves multiple queries in one call",
			!run.isError && run.says("# function"), run.text);

		test.write("fa1.php", "<?php\nconst K = 1;\n");
		test.write("fa2.php", "<?php\nconst K = 2;\n");
		run = callTool("ft_grep", Json::object({{"files", Json::list({test.pathOf("fa1.php"), test.pathOf("fa2.php")})},
			{"matches", Json::list({"const K"})}}));
		test.check("ft_grep matches spans several files in one call",
			!run.isError && run.says("fa1.php") && run.says("fa2.php"), run.text);
	}

	void searchedFolders(testCase& test) {
		test.write("tree/.claude/worktrees/wt/copy.php", "needle in a worktree copy\n");
		test.write("tree/one.php", "hello needle\n");
		test.write("tree/sub/two.js", "needle there\n");
		const Json search = Json::object({{"pattern", "needle"}, {"files", Json::list({test.pathOf("tree")})},
			{"recursive", true}});
		reply run = callTool("ft_grep", search);
		test.check("ft_grep recursive walks a directory",
			!run.isError && run.says("one.php") && run.says("two.js"), run.text);
		test.check("ft_grep recursive skips .claude by default", !run.says("copy.php"), run.text);
		test.check("ft_grep leaves a unique match untagged",
			!run.isError && run.says("needle") && !run.says("[unique]") && !run.says("pin @"), run.text);
		run = callTool("ft_grep", search.with(Json::object({{"include", "*.php"}})));
		test.check("ft_grep recursive include filters by glob, naming the file it left out",
			!run.isError && run.says("one.php")
			&& !run.says("two.js:1:") && run.says("sub/two.js:1; add *.js to include"), run.text);
		run = callTool("ft_grep", search.with(Json::object({{"exclude", "sub"}})));
		test.check("ft_grep recursive exclude prunes a directory by name",
			!run.isError && run.says("one.php") && !run.says("two.js"), run.text);
		run = callTool("ft_grep", search.with(Json::object({{"plain", true}})));
		test.check("ft_grep plain suppresses the tag", !run.isError && !run.says("[unique]"), run.text);
	}

	// Next.js routes: a folder named [id] beside the one its brackets match as a class.
	void bracketNames(testCase& test) {
		test.write("pages/[id]/index.tsx", "export default function IdPage() {\n\treturn 'id page';\n}\n");
		test.write("pages/i/index.tsx", "export function DecoyPage() {\n\treturn 'decoy page';\n}\n");
		const Json edit = Json::object({{"op", "replace"}, {"anchor", "\treturn 'id page';"},
			{"with", "\treturn 'id page edited';"}});
		reply run = callTool("ft_batch",
			Json::object({{"base", test.folder()}, {"pages/[id]/index.tsx", Json::list({edit})}}));
		test.check("ft_batch edits a file under a [id] folder",
			!run.isError && text::contains(test.read("pages/[id]/index.tsx"), "id page edited"), run.text);
		run = callTool("ft_grep",
			Json::object({{"base", test.folder()}, {"pattern", "page"}, {"files", Json::list({"pages/[id]/*.tsx"})}}));
		test.check("ft_grep through a [id] folder searches it, not a folder the brackets match as a class",
			!run.isError && run.says("id page edited") && !run.says("decoy"), run.text);
	}

	const testGroup GROUP("mcp", {{"files shown", shownFiles}, {"declarations and blocks", declarationsAndBlocks},
		{"files searched", searchedFiles}, {"folders searched", searchedFolders}, {"names with brackets", bracketNames}});
}
