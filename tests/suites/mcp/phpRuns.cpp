// ft_run on inline code, and its note on scripts that start programs themselves.
#include "basedCalls.h"
#include "files.h"
#include "process.h"

namespace {
	using basedCalls::callInBase;
	using reply = mcpClient::reply;

	void inlineCode(testCase& test) {
		if(process::find("php").empty()) return;
		reply run = callInBase("ft_run", {{"code", "echo 6 * 7, \" \", basename(getcwd());"}});
		test.check("ft_run code runs inline PHP in base, like php -r",
			!run.isError && run.says("42 " + files::nameOf(test.folder())), run.text);
		run = callInBase("ft_run", {{"code", "<?php\necho $argv[1];"}, {"args", Json::list({"-x"})}});
		test.check("ft_run code drops an opening tag and passes args", !run.isError && run.says("-x"), run.text);
		run = callInBase("ft_run", {{"code", "echo 1;"}, {"file", "one.php"}});
		test.check("ft_run takes file or code, not both", run.isError && run.says("not both"), run.text);
		run = callInBase("ft_run", {{"code", "echo 1 + 1;"}, {"hardened", true}});
		test.check("ft_run code runs hardened too", !run.isError && run.says("exit 0") && run.says("\n2"), run.text);
	}

	void hardenedCode(testCase& test) {
		if(process::find("php").empty()) return;
		const std::string left = "echo implode(' ', array_filter(['exec', 'ini_set', 'ini_alter', 'posix_kill', "
			"'mail', 'mb_send_mail', 'gethostbyname', 'dns_get_record', 'checkdnsrr', 'posix_mkfifo', 'fsockopen'], "
			"'function_exists')), '.';";
		reply run = callInBase("ft_run", {{"code", left}, {"hardened", true}});
		test.check("hardened code has no function that leads out", !run.isError && run.says("\n."), run.text);
		const std::string logging = "var_dump(error_log('text', 1, 'a@b.test')); error_log('to stderr');";
		run = callInBase("ft_run", {{"code", logging}, {"hardened", true}});
		test.check("it sends no mail with error_log",
			!run.isError && run.says("bool(false)") && !run.says("sendmail"), run.text);
		test.check("and writes to stderr with it", run.says("to stderr"), run.text);
	}

	void startedPrograms(testCase& test) {
		if(process::find("php").empty()) return;
		reply run = callInBase("ft_run", {{"code", "$status = 0; exec(\"true\", $lines, $status); echo \"ran $status\";"}});
		test.check("ft_run of a script that starts programs itself names ft_each and ft_retry",
			!run.isError && run.says("ran 0")
			&& run.says("this script starts programs itself (exec): ft_each runs one step per item"), run.text);
		run = callInBase("ft_run", {{"code", "$db = new stdClass; echo \"no programs\";"}});
		test.check("a script that starts no program gets no such note",
			run.says("no programs") && !run.says("starts programs itself"), run.text);
	}

	// The note ft_run gives the code, which returns before it does anything.
	std::string ownRunnerNote(const std::string& code) {
		mcpClient server(mcpSuite::serverOptions());
		const Json arguments = Json::object({{"code", "return; " + code}});
		return text::join("", server.notesOf("ft_run", arguments, "starts programs itself"));
	}

	void starters(testCase& test) {
		if(process::find("php").empty()) return;
		for(const std::string call : {"shell_exec(\"a\")", "system(\"a\")", "passthru(\"a\")", "proc_open($c, $d, $p)",
			"popen(\"a\", \"r\")"}) {
			test.check("the own-runner note reads " + call, !ownRunnerNote(call + ";").empty());
		}
		const std::string both = ownRunnerNote("exec(\"a\"); proc_open($c, $d, $p); exec(\"b\");");
		test.check("the own-runner note names each starter once, in the order written, and ft_retry",
			text::contains(both, "itself (exec, proc_open):") && text::contains(both, "ft_retry reruns one step until it works"),
			both);
	}

	void namesakes(testCase& test) {
		if(process::find("php").empty()) return;
		for(const std::string call : {"$pdo->exec(\"a\")", "Db::exec(\"a\")", "$exec(\"a\")", "\\Db\\exec(\"a\")",
			"myexec(\"a\")"}) {
			const std::string note = ownRunnerNote(call + ";");
			test.check("the own-runner note passes over " + call, note.empty(), note);
		}
	}

	const testGroup GROUP("mcp", {{"inline PHP", inlineCode}, {"hardened PHP", hardenedCode},
		{"scripts that start programs", startedPrograms},
		{"calls that start programs", starters}, {"calls named like them", namesakes}});
}
