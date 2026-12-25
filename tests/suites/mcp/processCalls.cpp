// ft_ps, ft_kill, ft_port and ft_wait on processes, ports and files of the test, and ft_whoami.
#include "basedCalls.h"
#include "fakeServers.h"
#include "process.h"
#include "regex.h"

#include <unistd.h>

namespace {
	using basedCalls::callInBase;
	using basedCalls::step;
	using mcpSuite::callTool;
	using reply = mcpClient::reply;

	// Words no other process of this machine has.
	std::string uniqueWord(const std::string& start) {
		return start + "-" + std::to_string(::getpid());
	}

	void foundProcesses(testCase& test) {
		const std::string marker = uniqueWord("ps-marker");
		const startedProgram sleeper = startedProgram::sleeper({marker});
		reply run = callTool("ft_ps", Json::object({{"pattern", marker}}));
		test.check("ft_ps finds a process by its command line",
			!run.isError && run.says(marker) && text::startsWith(run.text, "1 process matching"), run.text);
		const std::string missing = uniqueWord("no-such-process");
		run = callTool("ft_ps", Json::object({{"pattern", missing}}));
		test.check("ft_ps says plainly when nothing matches",
			!run.isError && text::trim(run.text) == "no process matches " + missing, run.text);
	}

	void killedProcesses(testCase& test) {
		const std::string marker = uniqueWord("kill-marker");
		startedProgram victim = startedProgram::sleeper({marker});
		reply run = callTool("ft_kill",
			Json::object({{"pids", Json::list({static_cast<long long>(victim.pid())})}, {"dry", true}}));
		test.check("ft_kill takes pids as JSON numbers",
			!run.isError && run.says("pid " + victim.pidText() + " would be sent TERM") && victim.isRunning(), run.text);
		run = callTool("ft_kill", Json::object({{"pattern", marker}}));
		test.check("ft_kill ends a process by pattern",
			!run.isError && run.says("pid " + victim.pidText() + " ended by TERM"), run.text);
		victim.ending();
		run = callTool("ft_kill", Json::object({{"pattern", marker}}));
		test.check("ft_kill answers a miss with a sentence, not an error",
			!run.isError && run.says("no process matches"), run.text);
	}

	void ports(testCase& test) {
		loopbackSocket listener;
		const std::string port = listener.portText();
		reply run = callTool("ft_port", Json::object({{"port", listener.port()}}));
		test.check("ft_port names the process listening on a port",
			!run.isError && text::startsWith(run.text, "port " + port + ": listening on 127.0.0.1 (tcp), pid "), run.text);
		run = callTool("ft_port", Json::object({{"ports", port + ", 1"}}));
		test.check("ft_port reads several ports in one text as the list they are",
			!run.isError && text::startsWith(run.text, "2 ports: " + port + " listening, 1 "), run.text);
		run = mcpSuite::callPipe(Json::list({step("port", {{"ports", port + ",1"}}), step("port", {{"ports", ""}})}));
		test.check("and so does a step, and an empty text as no port",
			run.says("2 ports: " + port + " listening, 1 ")
				&& regex::matches("~\\d listening sockets? on ~", run.text), run.text);
		listener.close();
		run = callTool("ft_port", Json::object({{"port", listener.port()}}));
		test.check("ft_port says plainly when nothing listens and points at ft_reach for a connection test", !run.isError
			&& text::startsWith(run.text, "port " + port + ": nothing listening; ft_reach target=\"127.0.0.1:" + port
				+ "\" tests a connection") && !run.says("\n"), run.text);
	}

	void waits(testCase& test) {
		test.write("one.php", "<?php\n$one = 1;\n");
		reply run = callInBase("ft_wait", {{"file", "one.php"}});
		test.check("ft_wait resolves a relative path against base",
			!run.isError && text::startsWith(run.text, "met after ") && run.says("one.php already exists"), run.text);
		run = callInBase("ft_wait", {{"gone", "one.php"}, {"timeout", 0.2}});
		test.check("ft_wait reports a timeout as an answer",
			!run.isError && text::startsWith(run.text, "timed out after 0.2s: "), run.text);
	}

	void usualPrograms(testCase& test) {
		if(process::find("php").empty()) return;
		const reply run = callTool("ft_whoami", Json::object({{"tools", true}}));
		test.check("ft_whoami tools=true looks for the usual programs", !run.isError && run.says("on PATH: php "), run.text);
	}

	const testGroup GROUP("mcp", {{"processes found", foundProcesses}, {"processes ended", killedProcesses},
		{"ports", ports},
		{"waits", waits}, {"programs looked for", usualPrograms}});
}
