// ft_exec: the programs it runs without a shell, and what it answers for those it does not.
#include "basedCalls.h"

namespace {
	using basedCalls::callInBase;
	using basedCalls::pipeInBase;
	using basedCalls::step;
	using reply = mcpClient::reply;

	void writeFiles(testCase& test) {
		test.write("one.php", "<?php\n$one = 1;\n");
		test.write("two.php", "<?php\n$two = 2;\n");
		test.write("long.txt", "1\n2\n3\n4\n");
	}

	reply commandLine(const std::string& line) {
		return callInBase("ft_exec", {{"command", line}});
	}

	reply program(const std::string& name, const Strings& arguments) {
		return callInBase("ft_exec", {{"command", name}, {"args", arguments}});
	}

	void programsRun(testCase& test) {
		writeFiles(test);
		reply run = callInBase("ft_exec", {{"command", "sort"}, {"stdin", "b\na\n"}});
		test.check("ft_exec runs an allowed program with stdin and no shell",
			!run.isError && text::startsWith(run.text, "exit 0") && run.says("a\nb"), run.text);
		run = program("diff", {"one.php", "two.php"});
		test.check("ft_exec reports a non-zero exit as a result, not an error",
			!run.isError && text::startsWith(run.text, "exit 1") && run.says("$two"), run.text);
		run = commandLine("sort -r 'long.txt'");
		test.check("ft_exec splits a command line given as one text",
			!run.isError && text::startsWith(run.text, "exit 0"), run.text);
		test.write("odd ", "print('odd')\n");
		run = commandLine(" python3 odd\\  ");
		test.check("a blank a backslash escapes at its end belongs to the last word",
			text::startsWith(run.text, "exit 0") && run.says("odd"), run.text);
		run = pipeInBase({step("show", {{"file", "long.txt"}, {"start", 1}, {"end", 3}}),
			step("exec", {{"pipe", "text"}, {"command", "sort"}, {"args", Json::list({"-r"})}})});
		test.check("ft_exec reads piped text on stdin as a pipe step",
			!run.isError && run.says("# show long.txt | exec sort"), run.text);
		test.write("passes.py", "print('1..1')\nprint('ok 1 - a')\n");
		run = mcpSuite::callTool("ft_test", Json::object({{"dir", test.folder()}, {"command", "python3 passes.py"}}));
		test.check("ft_test splits a command line given as one text", !run.isError && run.says("1 passed"), run.text);
	}

	void programsWithTools(testCase& test) {
		writeFiles(test);
		reply run = program("cat", {"one.php"});
		test.check("ft_exec refuses a program ft has a tool for and names the tool",
			run.isError && run.says("ft_show"), run.text);
		const std::vector<std::pair<std::string, std::string>> toolsByProgram = {{"tar", "ft_archive"},
			{"unzip", "ft_archive"}, {"xz", "ft_archive"}, {"zcat", "ft_show"}, {"bzip2", "ft_archive"}, {"nc", "ft_reach"}};
		Strings unrouted;
		for(const auto& [name, tool] : toolsByProgram) {
			run = program(name, {"-h"});
			if(!run.isError || !run.says(name + " has an ft tool: use " + tool)) unrouted.push_back(name + ": " + run.text);
		}
		test.check("ft_exec refuses tar, unzip, xz, zcat, bzip2 and nc by naming ft_archive, ft_show or ft_reach",
			unrouted.empty(), text::join("\n", unrouted));
		run = commandLine("cowsay");
		test.check("ft_exec names its list for a program not on it",
			run.isError && run.says("not on") && run.says("jq"), run.text);
	}

	void readyCalls(testCase& test) {
		const std::vector<std::pair<std::string, std::string>> callsByCommand = {
			{"ls -la", R"(ft_ls paths=["."])"},
			{"ls -lt logs", R"(ft_ls paths=["logs"] sort="time")"},
			{"grep -rn alpha src", R"(ft_grep pattern="alpha" files=["src"] recursive=true)"},
			{"grep -E 'a|b' x.log", R"(ft_grep pattern="a|b" files=["x.log"])"},
			{"find . -name '*.log' -size +10M -mtime -1", R"(ft_find paths=["."] name="*.log" size="+10M" newer="1d")"},
			{"stat -c %s a.txt", R"(ft_stat paths=["a.txt"])"},
			{"ps aux", "ft_ps"},
			{"ps -p 12", "ft_ps pid=12"},
			// These have no sure counterpart, so the tool alone is named.
			{R"(grep 'a\|b' x.log)", "ft_grep"},
			{"grep alpha", "ft_grep"},
			{"find . -mtime +7", "ft_find"},
			{"find . -name x -delete", "ft_find"},
		};
		for(const auto& [asked, ready] : callsByCommand) {
			const reply run = commandLine(asked);
			test.check("ft_exec refuses " + asked + " with the call that does it",
				run.isError && text::endsWith(run.text, "has an ft tool: use " + ready), run.text);
		}
	}

	// The ft tools that do what a shell is called for.
	bool namesRoutes(const reply& run) {
		return run.says("ft_pipe") && run.says("ft_each") && run.says("ft_retry") && run.says("ft_job")
			&& run.says("ft_run code");
	}

	void shells(testCase& test) {
		writeFiles(test);
		reply run = program("bash", {"-c", "echo hi"});
		test.check("ft_exec refuses a shell and says to ask the user", run.isError && run.says("ask the user"), run.text);
		test.check("and names the ft tools that do what a shell is called for", namesRoutes(run), run.text);
		run = commandLine("sort long.txt | uniq -c > l.out");
		test.check("ft_exec says that command takes no shell syntax, and what does it here", run.isError
			&& run.says("command is one program, run without a shell, and it holds shell syntax (|)") && namesRoutes(run),
			run.text);
		run = commandLine("jq -n '\"a|b\"'");
		test.check("an operator inside quotes is no shell syntax", !run.isError && run.says("a|b"), run.text);
		run = commandLine("sort $1");
		test.check("a numbered parameter is shell syntax too",
			run.isError && run.says("it holds shell syntax ($)"), run.text);
	}

	void expandedWords(testCase& test) {
		writeFiles(test);
		for(const std::string asked : {"sort *.php", "sort [ol]*.php", "sort ~/x", "sort one.php t?o.php"}) {
			const reply run = commandLine(asked);
			test.check("ft_exec says that only a shell expands: " + asked,
				run.isError && run.says("only a shell puts paths in the place of"), run.text);
		}
		for(const std::string asked : {"sort '*.php'", "sort nothing-like-it*.php", "jq -n [1][0]"}) {
			const reply run = commandLine(asked);
			test.check("a word no shell would change is handed on: " + asked,
				!run.isError && text::startsWith(run.text, "exit "), run.text);
		}
	}

	void curlOptions(testCase& test) {
		const std::string closed = "http://127.0.0.1:1/";
		const std::vector<Strings> discardingOptions = {{"-s", "-o", "/dev/null"}, {"-so", "/dev/null"},
			{"--output", "/dev/null"}};
		for(const Strings& discarding : discardingOptions) {
			Strings arguments = discarding;
			arguments.push_back(closed);
			const reply run = program("curl", arguments);
			test.check("ft_exec curl takes " + text::join(" ", discarding) + ", which writes no file",
				!run.isError && text::startsWith(run.text, "exit 7"), run.text);
		}
		reply run = program("curl", {"-o", "page.html", closed});
		test.check("and no other file", run.isError && run.says("curl -o is not among the options"), run.text);
		run = program("curl", {"-X", "POST", closed});
		test.check("ft_exec refuses curl options that send data", run.isError && run.says("-X"), run.text);
		const std::vector<Strings> formats = {{"-w", "@f.txt"}, {"--write-out", "@f.txt"}, {"--write-out=@f.txt"}};
		for(const Strings& format : formats) {
			Strings arguments = format;
			arguments.push_back(closed);
			run = program("curl", arguments);
			test.check("and a format read from a file, given as " + text::join(" ", format),
				run.isError && run.says("one read from a file may hold that"), run.text);
		}
	}

	const testGroup GROUP("mcp", {{"programs run without a shell", programsRun},
		{"programs ft has a tool for", programsWithTools},
		{"commands answered with a call", readyCalls}, {"shells and their syntax", shells},
		{"words a shell expands", expandedWords},
		{"options of curl", curlOptions}});
}
