// The wrong runner answers with the right call, and what ft_exec takes and refuses of a command line.
#include "mcpCalls.h"
#include "regex.h"

namespace {
	using mcpCalls::basedTools;

	void otherLanguages(testCase& test) {
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_run", {{"file", "node"}, {"args", Json::list({"--test"})}});
		test.check("ft_run file=node runs it as ft_exec does and names ft_test for its counts", !run.isError
			&& run.says("note: ft_run runs PHP, so this ran as ft_exec command=\"node\"")
			&& run.says("ft_test command=[\"node\",\"--test\"]"), run.text);
		test.write("app.py", "import sys\nprint(sys.argv[1], sys.stdin.read())\n");
		run = tools.call("ft_run", {{"file", "app.py"}, {"args", Json::list({"one"})}, {"stdin", "two"}});
		test.check("ft_run of a .py file runs it with its arguments and stdin, saying how", !run.isError
			&& run.says("\none two\n")
			&& run.says("note: ft_run runs PHP, so this ran as ft_exec command=\"python3\""), run.text);
		run = tools.call("ft_run", {{"file", "app.py"}, {"hardened", true}});
		test.check("but not outside the sandbox that hardened asks for",
			run.isError && run.says("hardened sandboxes PHP alone"), run.text);
	}

	void otherCode(testCase& test) {
		if(process::find("php").empty()) return;
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_run", {{"code", "console.log(1 + 1)"}});
		test.check("ft_run of JavaScript code runs it",
			!run.isError && run.says("\n2\n") && run.says("ran as ft_exec command=\"node\""), run.text);
		run = tools.call("ft_run", {{"code", "require('x.php');\n$a = ;"}});
		test.check("PHP that does not parse is no other language", run.says("Parse error") && !run.says("ft_exec"), run.text);
		run = tools.call("ft_run", {{"code", "node --test"}});
		test.check("a command line as code is told that code is PHP, and the call that runs it", run.isError
			&& run.text == "ft_run: code is PHP, and this is a command line: ft_exec command=\"node --test\"", run.text);
		run = tools.call("ft_run", {{"code", "cd sub && node --test"}});
		test.check("and one that needs a shell what does it here",
			run.isError && run.says("code is PHP") && run.says("ft_pipe chains programs"), run.text);
	}

	void phpByExec(testCase& test) {
		if(process::find("php").empty()) return;
		test.write("hello.php", "<?php echo 'hi ', $argv[1], \"\\n\";\n");
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_exec", {{"command", "php"}, {"args", Json::list({"hello.php", "there"})}});
		test.check("ft_exec of php x.php runs it as ft_run, with no note",
			!run.isError && run.says("hi there") && !run.says("note:"), run.text);
		run = tools.call("ft_exec", {{"command", "php"}, {"stdin", "in"},
			{"args", Json::list({"-r", "echo \"hello \", $argv[1], \" \", stream_get_contents(STDIN);", "you"})}});
		test.check("so does ft_exec of php -r, with its arguments and stdin",
			!run.isError && run.says("hello you in") && !run.says("note:"), run.text);
		run = tools.call("ft_exec", {{"command", "php"}, {"args", Json::list({"-l", "hello.php"})}});
		test.check("ft_exec of any other php call names ft_run", run.isError && run.says("use ft_run"), run.text);
	}

	void commandAsList(testCase& test) {
		const mcpClient::reply run = basedTools(test).call("ft_exec", {{"command", Json::list({"jq", "-n", "6 * 7"})}});
		test.check("ft_exec takes a whole command line as a list, the program first, as ft_test does",
			!run.isError && run.says("42"), run.text);
	}

	void curlOptions(testCase& test) {
		const basedTools tools(test);
		const std::string nobodysUrl = "http://127.0.0.1:9/";
		const std::vector<Strings> writing = {{"-LO"}, {"-sSo", "out.txt"}, {"--json", "{}"}, {"--data-binary", "@x"},
			{"-K", "c.txt"}, {"-D", "h.txt"}, {"-c", "jar.txt"}, {"--trace", "t.txt"}, {"--remote-header-name"},
			{"--stderr", "e.txt"}};
		for(const Strings& flags : writing) {
			Json arguments = flags;
			arguments.push(nobodysUrl);
			const mcpClient::reply sent = tools.call("ft_exec", {{"command", "curl"}, {"args", arguments}});
			test.check("ft_exec refuses curl " + flags[0] + ", which writes or sends",
				sent.isError && sent.says("is not among the options its curl takes"), sent.text);
		}
		const mcpClient::reply read = tools.call("ft_exec", {{"command", "curl"},
			{"args", Json::list({"-sSL", "-H", "Accept: text/plain", "--max-time=1", nobodysUrl})}});
		test.check("ft_exec runs a reading curl, flags clustered or not, and answers its exit",
			!read.says("not among the options") && regex::matches("~exit \\d+~", read.text), read.text);
	}

	const testGroup GROUP("mcp", {{"files of another language", otherLanguages}, {"code of another language", otherCode},
		{"php by ft_exec", phpByExec}, {"a command line as a list", commandAsList}, {"curl by ft_exec", curlOptions}});
}
