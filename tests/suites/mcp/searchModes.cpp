// The paths and modes of ft_grep and ft_ls, and ft_mv and ft_rm on several files at once.
#include "basedCalls.h"
#include "files.h"

namespace {
	using basedCalls::callInBase;
	using basedCalls::parameters;
	using reply = mcpClient::reply;

	void writeFiles(testCase& test) {
		test.write("one.php", "<?php\n$one = 1;\n");
		test.write("two.php", "<?php\n$two = 2;\n");
	}

	reply search(parameters given) {
		return callInBase("ft_grep", given);
	}

	void listsOfPaths(testCase& test) {
		writeFiles(test);
		// With more than one file left to search, the lines of an answer name theirs.
		test.write("decl.php", "<?php\nfunction alpha() {\n\treturn 1;\n}\n");
		reply run = search({{"pattern", "<\\?php"}, {"files", "one.php two.php"}});
		test.check("several paths in one text with spaces are read as the list they are",
			!run.isError && text::startsWith(run.text, "2 matching lines in 2 of 2 files"), run.text);
		run = search({{"pattern", "\\$(one|two)"}, {"files", Json::list({"*.php"})}, {"exclude", "two*"}});
		test.check("ft_grep expands a glob against base and applies exclude to it",
			!run.isError && run.says("one.php:2:") && !run.says("two.php"), run.text);
		run = search({{"pattern", "\\$(one|two)"}, {"files", "[\"one.php\", \"two.php\"]"}});
		test.check("a list sent as one JSON string is read as the list",
			!run.isError && run.says("one.php:2:") && run.says("two.php:2:"), run.text);
	}

	void modes(testCase& test) {
		writeFiles(test);
		test.write("long.txt", "1\n2\n");
		const Json both = Json::list({"one.php", "two.php"});
		reply run = search({{"pattern", "\\$\\w+"}, {"files", both}, {"only_matching", true}});
		test.check("ft_grep only_matching prints the matched text alone",
			!run.isError && run.says("one.php:2:$one") && !run.says("= 1;"), run.text);
		run = search({{"pattern", "two"}, {"files", both}, {"files_only", true}});
		test.check("ft_grep files_only prints the matching file names, relative to base",
			!run.isError && text::trim(run.rows()) == "two.php", run.text);
		run = mcpSuite::callTool("ft_grep", Json::object({{"base", test.newFolder()}, {"pattern", "two"},
			{"files", Json::list({test.pathOf("one.php"), test.pathOf("two.php")})}, {"files_only", true}}));
		test.check("ft_grep prints a file outside base as its whole path",
			!run.isError && text::trim(run.rows()) == test.pathOf("two.php"), run.text);
		run = search({{"pattern", "one"}, {"files", Json::list({"one.php"})}, {"invert", true}});
		test.check("ft_grep invert prints the lines that do not match",
			!run.isError && run.says("<?php") && !run.says("$one"), run.text);
		run = callInBase("ft_ls", {{"paths", Json::list({"."})}, {"include", "*.php"}});
		test.check("ft_ls lists a directory against base, filtered by include",
			!run.isError && run.says("one.php") && !run.says("long.txt") && !run.says("/./"), run.text);
		run = callInBase("ft_ls", {{"paths", Json::list({"one.php"})}});
		test.check("a tool's first row keeps its leading spaces",
			!run.isError && text::startsWith(run.rows(), " "), run.text);
	}

	void moves(testCase& test) {
		for(const std::string name : {"p.txt", "q.txt", "inbox/bill-2026-03-14.csv", "inbox/2026-04-01-totals.csv",
			"inbox/archive/bill-2025-10-01.csv"}) {
			test.write(name, name);
		}
		reply run = callInBase("ft_mv", {{"moves", Json::list({Json::object({{"from", "p.txt"}, {"to", "x/p.txt"}}),
			Json::object({{"from", "q.txt"}, {"to", "y/q.txt"}})})}, {"parents", true}});
		test.check("ft_mv moves=[{from,to}] with parents moves each into its new folder",
			!run.isError && files::isFile("x/p.txt") && files::isFile("y/q.txt"), run.text);
		run = callInBase("ft_mv", {{"from", "inbox"}, {"regex", "(\\d{4})-(\\d{2})-\\d{2}\\.csv$"},
			{"to", "ledger/{1}/{2}/"}});
		test.check("ft_mv from a folder with regex moves the files whose name matches to the folders its groups name",
			!run.isError && files::isFile("ledger/2026/03/bill-2026-03-14.csv") && files::isFile("inbox/2026-04-01-totals.csv")
			&& files::isFile("inbox/archive/bill-2025-10-01.csv")
			&& text::startsWith(run.text, "moved 1 path selected in inbox/"), run.text);
	}

	void deletes(testCase& test) {
		for(const std::string name : {"r.txt", "build/x.tmp", "build/out/y.tmp", "build/z.tmp.md"}) test.write(name, name);
		reply run = callInBase("ft_rm", {{"files", Json::list({"r.txt", "nope.txt"})}});
		test.check("ft_rm files=[...] with one missing deletes none and names it",
			run.isError && run.says("nope.txt") && files::isFile("r.txt"), run.text);
		run = callInBase("ft_rm", {{"files", Json::list({"build"})}, {"name", "*.tmp"}, {"recursive", true}});
		test.check("ft_rm files=[folder] with name and recursive deletes the matching files below it and counts them",
			!run.isError && !files::exists("build/x.tmp") && !files::exists("build/out/y.tmp") && files::isFile("build/z.tmp.md")
			&& text::startsWith(run.text, "deleted 2 files selected under build/"), run.text);
	}

	const testGroup GROUP("mcp", {{"lists of paths", listsOfPaths}, {"modes of ft_grep and ft_ls", modes},
		{"files moved together", moves}, {"files deleted together", deletes}});
}
