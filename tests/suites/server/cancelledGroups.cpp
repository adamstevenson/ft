// What is left of a program's process group when its call is taken back, and how soon a call is taken back.
#include "files.h"
#include "serverChecks.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <csignal>

using serverChecks::endlessCalls;

namespace {
	bool isRunning(const testCase& test, pid_t pid) {
		const std::string status = test.read("/proc/" + std::to_string(pid) + "/stat");
		return !status.empty() && !text::contains(status, ") Z ");
	}

	// The shell ends at once, so its sleep is no longer under the program: init has it, or whoever stands in for init.
	void childOfAnEndedShell(testCase& test) {
		mcpClient server(serverChecks::atHome(test));
		server.ask("ft_exec", serverChecks::programCall("python3", {"-c", "import subprocess, time; "
			"subprocess.run([\"sh\", \"-c\", \"sleep 60 & echo $! > started; mv started orphan\"]); time.sleep(60)"}));
		if(!waitFor([]() { return files::isFile("orphan"); })) test.stop("the program did not start");
		const pid_t orphan = static_cast<pid_t>(text::toInteger(test.read("orphan")));
		test.check("a child runs whose own parent has ended", isRunning(test, orphan));
		server.cancel();
		const bool isGone = waitFor([&]() { return !isRunning(test, orphan); });
		test.check("it ends with the call that is taken back", isGone);
		if(!isGone) ::kill(orphan, SIGKILL);
	}

	void behindPings(testCase& test) {
		constexpr int PINGS = 6;
		const endlessCalls calls(test);
		mcpClient server(calls.options());
		server.ask("ft_exec", calls.program());
		calls.comesToRun();
		const double asked = wallClock::preciseNow();
		for(int ping = 0; ping < PINGS; ping++) server.write(R"({"jsonrpc":"2.0","id":"ping","method":"ping"})");
		server.cancel();
		int answered = 0;
		while(answered < PINGS && server.nextReply()["id"] == Json("ping")) answered++;
		test.same("each ping during a call is answered", answered, PINGS);
		test.check("the call behind them is taken back", calls.comesToEnd());
		const double took = wallClock::preciseNow() - asked;
		test.check("and the pings together hold that up for one second, not for one each", took < PINGS / 2.0,
			std::to_string(took));
	}

	const testGroup GROUP("server", {{"a child of an ended shell", childOfAnEndedShell},
		{"a call taken back behind pings", behindPings}});
}
