// ft_each and ft_retry say that a program was stopped at its timeout, not that it was killed for want of memory.
#include "mcpCalls.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::step;
	using reply = mcpClient::reply;

	const std::string STOPPED = "KILLED after 1 seconds";

	Json sleeper(const std::string& before) {
		return step("exec", {{"command", Json::list({"python3", "-c", before + "import time; time.sleep(30)"})},
			{"timeout", 1}});
	}

	bool blamesTimeout(const reply& run) {
		return run.says(STOPPED) && !run.says("SIGKILL") && !run.says("exit 137");
	}

	void itemsStopped(testCase& test) {
		const basedTools tools(test);
		const Json two = Json::list({"1", "2"});
		reply run = tools.call("ft_each", {{"items", two}, {"step", sleeper("")}});
		test.check("ft_each says it of items that printed nothing",
			blamesTimeout(run) && run.says("same for all 2 items: " + STOPPED + ": no output"), run.text);
		run = tools.call("ft_each", {{"items", two}, {"step", sleeper("print('begin', flush=True); ")}});
		test.check("and of items that printed one line",
			blamesTimeout(run) && run.says("same for all 2 items: " + STOPPED + ": begin"), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"a"})},
			{"step", sleeper("print('begin\\nmore', flush=True); ")}});
		test.check("and in the row and over the output of one that printed more", blamesTimeout(run)
			&& run.says("a  " + STOPPED + "  begin") && run.says("---- a: " + STOPPED + "\nbegin\nmore"), run.text);
	}

	void attemptsStopped(testCase& test) {
		const basedTools tools(test);
		const reply run = tools.call("ft_retry", {{"attempts", 2}, {"interval", 0.1}, {"timeout", 20},
			{"step", sleeper("")}});
		test.check("ft_retry says it of each attempt", blamesTimeout(run)
			&& run.says("gave up after 2 attempts") && run.says("attempt 1: " + STOPPED), run.text);
	}

	void otherKills(testCase& test) {
		const basedTools tools(test);
		const Json command = Json::list({"python3", "-c", "import os; os.kill(os.getpid(), 9)"});
		const Json killed = step("exec", {{"command", command}});
		const reply run = tools.call("ft_each", {{"items", Json::list({"a"})}, {"step", killed}});
		test.check("a program killed by another keeps its signal", run.says("exit 137  killed by SIGKILL"), run.text);
	}

	const testGroup GROUP("mcp", {{"items stopped at a timeout", itemsStopped},
		{"attempts stopped at a timeout", attemptsStopped}, {"items killed otherwise", otherKills}});
}
