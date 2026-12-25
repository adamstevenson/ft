// How long a program that a call runs may last, what is kept of its output, and what it is given.
#include "process.h"
#include "regex.h"
#include "serverChecks.h"

#include <charconv>
#include <csignal>
#include <limits>

using serverChecks::atHome;
using serverChecks::verdictOf;

namespace {
	// Far less than the programs here last, and more than a busy machine makes of a call that ends at once.
	constexpr double SOON_SECONDS = 20;

	// The child a program left running, whose pid it wrote to the file child.
	void endChild(const testCase& test) {
		const pid_t child = static_cast<pid_t>(text::toInteger(test.read("child")));
		if(child > 0) ::kill(child, SIGKILL);
	}

	void childLeftRunning(testCase& test) {
		mcpClient server(atHome(test));
		const auto [answer, took] = server.python(
			"import subprocess; subprocess.Popen([\"sleep\", \"60\"]); print(\"done\")", 40);
		test.same("a program that leaves a child running has ended", verdictOf(answer), "exit 0");
		test.check("and its call ends with it", took < SOON_SECONDS, std::to_string(took));
		test.check("and what it wrote is there", answer.says("done"), answer.text);
	}

	void childOutOfItsGroup(testCase& test) {
		mcpClient server(atHome(test));
		const auto [answer, took] = server.python("import subprocess, time; "
			"child = subprocess.Popen([\"sleep\", \"60\"], start_new_session=True); "
			"open(\"child\", \"w\").write(str(child.pid)); time.sleep(60)", 2);
		endChild(test);
		test.same("a timeout ends a program whose child left its group", verdictOf(answer), "KILLED after 2 seconds");
		test.check("and does not wait for that child", took < SOON_SECONDS, std::to_string(took));
	}

	Json suiteCall(const testCase& test, const std::string& script, int timeout) {
		return Json::object({{"command", Json::list({"python3", script})}, {"timeout", timeout}, {"dir", test.folder()}});
	}

	void suiteWithoutOutput(testCase& test) {
		test.write("quiet.py", "import os, time\nprint('ok 1', flush=True)\nos.close(1)\nos.close(2)\ntime.sleep(60)\n");
		mcpClient server(atHome(test));
		const auto [answer, took] = server.timed("ft_test", suiteCall(test, "quiet.py", 1));
		test.check("a suite that closes its output is still held to its timeout", took < SOON_SECONDS,
			std::to_string(took));
		test.check("and is said to have timed out", answer.says("timed out after 1s"), answer.text);
	}

	void suiteWithChildLeft(testCase& test) {
		test.write("leaves.py", "import subprocess\nchild = subprocess.Popen(['sleep', '60'])\n"
			"open('child', 'w').write(str(child.pid))\nprint('1..1')\nprint('ok 1 - a')\n");
		mcpClient server(atHome(test));
		const mcpClient::reply answer = server.call("ft_test", suiteCall(test, "leaves.py", 40));
		endChild(test);
		test.check("a suite that ended did not time out", !answer.says("timed out"), answer.text);
	}

	void longErrors(testCase& test) {
		mcpClient server(atHome(test));
		const mcpClient::reply answer =
			server.python("import sys; [print(\"line\", n, file=sys.stderr) for n in range(5000)]", 20).first;
		test.check("a long stderr keeps its end", answer.says("line 4999"), answer.text);
		test.check("and says how much was cut", answer.says("stderr truncated: 28890 earlier bytes of it were cut"),
			answer.text);
	}

	void whatAProgramIsGiven(testCase& test) {
		mcpClient server(atHome(test));
		const mcpClient::reply variables = server.python("import os; print(sorted(name + \"=\" + os.environ[name] "
			"for name in (\"HOME\", \"PATH\")), len(os.environ))", 5).first;
		test.check("a program is given its variables whole", variables.says("['HOME=" + test.folder() + "', 'PATH="
			+ process::environmentValue("PATH") + "'] "), variables.text);

		const mcpClient::reply status = server.call("ft_exec", serverChecks::programCall("sort", {"/proc/self/status"}));
		const std::string shown = regex::first("~SigIgn:\\s*(\\w+)~", status.text).value_or(regex::match{})[1];
		unsigned long long ignored = 0;
		const bool isRead = std::from_chars(shown.data(), shown.data() + shown.size(), ignored, 16).ec == std::errc();
		test.check("a program does not ignore a broken pipe", isRead && (ignored & 1ULL << (SIGPIPE - 1)) == 0, status.text);
	}

	void pastAnyTimeout(testCase& test) {
		mcpClient server(atHome(test));
		const mcpClient::reply program = server.call("ft_exec", Json::object({{"command", "date"}, {"timeout", 1e30}}));
		test.check("ft_exec takes a timeout past any number of seconds as a long one", program.says("timeout 100000000s"),
			program.text);
		if(process::find("php").empty()) return;
		const mcpClient::reply code = server.call("ft_run",
			Json::object({{"code", "echo 1;"}, {"timeout", std::numeric_limits<long long>::max()}}));
		test.check("ft_run takes a timeout past any number of seconds as a long one", code.says("timeout 100000000s"),
			code.text);
	}

	// It ends the sentence above it too, which says how many seconds the retry took.
	void shortOutputOfARetry(testCase& test) {
		mcpClient server(atHome(test));
		const Json step = Json::object({{"tool", "exec"}}).with(
			serverChecks::programCall("python3", {"-c", "print(\"s\")"}));
		const mcpClient::reply answer = server.call("ft_retry", Json::object({{"step", step}}));
		test.check("a retry shows an output that its own sentence happens to end in",
			text::endsWith(answer.text, "\ns"), answer.text);
	}

	const testGroup GROUP("server", {{"a child left running", childLeftRunning},
		{"a child out of its group", childOutOfItsGroup}, {"a suite that closes its output", suiteWithoutOutput},
		{"a suite that leaves a child", suiteWithChildLeft}, {"a long stderr", longErrors},
		{"what a program is given", whatAProgramIsGiven}, {"huge timeouts", pastAnyTimeout},
		{"the short output of a retry", shortOutputOfARetry}});
}
