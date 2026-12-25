// A program run again in a session has the number of the run on its heading.
#include "mcpCalls.h"
#include "regex.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::step;

	const std::string NUMBERED = "in this session";

	void writeSync(testCase& test) {
		test.write("bin/sync.php", "<?php echo 'synced';\n");
	}

	void runsOfAFile(testCase& test) {
		if(process::find("php").empty()) return;
		writeSync(test);
		const basedTools tools(test);
		const Json base = tools.base();
		mcpClient server(tools.options());
		mcpClient::reply run = server.call("ft_run", Json::object({{"base", base}, {"file", "bin/sync.php"}}));
		test.check("a program's first run in a session has no number", !run.says(NUMBERED), run.text);
		const Json steps = Json::list({step("run", {{"file", "bin/sync.php"}, {"as", "a1"}}),
			step("ft_run", {{"file", tools.base() + "/bin/sync.php"}, {"as", "a2"}}), step("show", {{"file", "x.txt"}})});
		run = server.call("ft_pipe", Json::object({{"base", base}, {"steps", steps}}));
		test.check("each run of a pipe has the session's number for it on its own heading",
			regex::matches("~^steps\\[0\\] \\(run\\): exit 0 \\([^)]*\\) - run 2 of bin/sync\\.php in this session$~m", run.text)
			&& regex::matches("~^steps\\[1\\] \\(run\\): exit 0 \\([^)]*\\) - run 3 of /.+ in this session$~m", run.text),
			run.text);
		const Json inlineCode = Json::object({{"code", "echo 1;"}, {"base", base}});
		server.call("ft_run", inlineCode);
		run = server.call("ft_run", inlineCode);
		test.check("a run of code, not a file, has no number", !run.says(NUMBERED), run.text);
	}

	void runsThatFailed(testCase& test) {
		if(process::find("php").empty()) return;
		test.write("bin/flaky.php", "<?php\n$count = (int)@file_get_contents(__DIR__ . '/count') + 1;\n"
			"file_put_contents(__DIR__ . '/count', $count);\nif($count < 3) exit(75);\n");
		const basedTools tools(test);
		mcpClient server(tools.options());
		server.call("ft_run", Json::object({{"base", tools.base()}, {"file", "bin/flaky.php"}}));
		const Json again = step("run", {{"file", "bin/flaky.php"}});
		const mcpClient::reply run = server.call("ft_pipe",
			Json::object({{"base", tools.base()}, {"steps", Json::list({again, again})}}));
		test.check("and says how the earlier runs ended when one of them failed",
			regex::matches("~^steps\\[0\\] .* - run 2 of bin/flaky\\.php in this session; before it: exit 75$~m", run.text)
			&& regex::matches("~^steps\\[1\\] .*exit 0 .* - run 3 of bin/flaky\\.php in this session; "
				"before it: exit 75, exit 75$~m", run.text), run.text);
	}

	void oneProgramByTwoTools(testCase& test) {
		if(process::find("php").empty()) return;
		writeSync(test);
		const basedTools tools(test);
		const Json base = tools.base();
		mcpClient server(tools.options());
		const Json byExec = step("exec", {{"command", Json::list({"php", "bin/sync.php"})}, {"base", base}});
		server.call("ft_pipe", Json::object({{"steps", Json::list({byExec})}}));
		mcpClient::reply run = server.call("ft_run", Json::object({{"base", base}, {"file", "bin/sync.php"}}));
		test.check("a script run through ft_exec and ft_run is one program",
			run.says(" - run 2 of bin/sync.php in this session"), run.text);
		run = server.call("ft_retry", Json::object({{"base", base}, {"step", step("run", {{"file", "bin/sync.php"}})}}));
		test.check("ft_retry says which run of the session its last attempt was", regex::matches(
			"~^succeeded on attempt 1 after [\\d.]+s; the last attempt was run 3 in this session$~m", run.text), run.text);
		const Json otherInput = Json::list({"php", "bin/sync.php", "other.json"});
		run = server.call("ft_exec", Json::object({{"command", otherInput}, {"base", base}}));
		test.check("the same program with other arguments is another program", !run.says(NUMBERED), run.text);
	}

	void runsOfItems(testCase& test) {
		if(process::find("php").empty()) return;
		writeSync(test);
		const basedTools tools(test);
		const Json base = tools.base();
		mcpClient server(tools.options());
		server.call("ft_run", Json::object({{"base", base}, {"file", "bin/sync.php"}, {"args", Json::list({"y"})}}));
		const mcpClient::reply run = server.call("ft_each", Json::object({{"base", base}, {"items", Json::list({"x", "y"})},
			{"step", step("run", {{"file", "bin/sync.php"}, {"args", Json::list({"{item}"})}})}}));
		test.check("an ft_each row numbers the run of an item run before, and no other",
			run.says("synced (run 2 in this session)") && text::countOf(run.text, NUMBERED) == 1, run.text);
	}

	void commandLines(testCase& test) {
		const basedTools tools(test);
		mcpClient server(tools.options());
		const Json date = Json::object({{"command", "date"}, {"args", Json::list({"-u"})}, {"base", tools.base()}});
		server.call("ft_exec", date);
		mcpClient::reply run = server.call("ft_exec", date.with(Json::object({{"base", tools.base() + "/"}})));
		test.check("an ft_exec command line run again is numbered",
			run.says(" - run 2 of date -u in this session"), run.text);
		const Json sorting = Json::object({{"command", "sort"}, {"stdin", "b\na\n"}, {"base", tools.base()}});
		server.call("ft_exec", sorting);
		run = server.call("ft_exec", sorting);
		test.check("a filter that reads its input again is no rerun", !run.says(NUMBERED), run.text);
	}

	const testGroup GROUP("mcp", {{"runs of a file", runsOfAFile}, {"runs that failed", runsThatFailed},
		{"one program by two tools", oneProgramByTwoTools}, {"runs of items", runsOfItems},
		{"command lines again", commandLines}});
}
