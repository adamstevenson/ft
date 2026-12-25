// What a server leaves behind when a signal or a client that has gone ends it in the middle of a call.
#include "regex.h"
#include "serverChecks.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <csignal>

using serverChecks::endlessCalls;

namespace {
	const std::string NOT_MADE = "an edit that was not checked is not made";

	void endedDuring(testCase& test, const endlessCalls& calls, const std::string& running, const std::string& tool,
		const Json& arguments) {
		const std::vector<std::pair<std::string, int>> endings = {{"SIGTERM", SIGTERM}, {"a client that has gone", SIGPIPE}};
		for(const auto& [ending, signal] : endings) {
			calls.forgetLast();
			serverChecks::leavingClient client(calls.options());
			client.ask(tool, arguments);
			test.check(running + " runs before " + ending, calls.comesToRun());
			test.check(running + " has a temporary file", !calls.temporaryFiles().empty());
			if(ending == "SIGTERM") {
				client.server().signal(signal);
			} else {
				client.hangUp();
			}
			test.same(ending + " ends the server while " + running + " runs", client.server().ending(5).signal, signal);
			test.check("and what the call started", calls.comesToEnd());
			test.same("and leaves no temporary file", calls.temporaryFiles(), Strings{});
		}
	}

	void duringAProgram(testCase& test) {
		const endlessCalls calls(test);
		endedDuring(test, calls, "a program", "ft_exec", calls.program());
	}

	void duringAnEdit(testCase& test) {
		const endlessCalls calls(test);
		endedDuring(test, calls, "an edit", "ft_batch", calls.edit());
		test.check(NOT_MADE, !calls.isEditMade());
	}

	// The copy of the server that does the edit, which waits for the program that checks it.
	pid_t copyAbove(const testCase& test, pid_t checker) {
		const std::string status = test.read("/proc/" + std::to_string(checker) + "/status");
		return static_cast<pid_t>(text::toInteger(regex::first("~^PPid:\\s*(\\d+)~m", status).value_or(regex::match{})[1]));
	}

	// A copy of the server that stands still is one that a busy machine gives no time to. It does so for longer than the
	// server waits for it to end by itself.
	void standStill(testCase& test, const endlessCalls& calls, const std::function<void()>& end) {
		if(!calls.comesToRun()) test.stop("the edit is not checked");
		const pid_t copy = copyAbove(test, calls.pid());
		if(copy <= 1) test.stop("the copy that edits is not found");
		::kill(copy, SIGSTOP);
		end();
		wallClock::sleep(1.2);
		::kill(copy, SIGCONT);
	}

	void leavesNothing(testCase& test, const std::string& ending, const endlessCalls& calls) {
		test.check(ending + " leaves no temporary file of an edit that gets no time",
			waitFor([&calls]() { return calls.temporaryFiles().empty(); }), text::join(" ", calls.temporaryFiles()));
		test.check(NOT_MADE, !calls.isEditMade());
	}

	void endedWithoutTime(testCase& test) {
		const endlessCalls calls(test);
		mcpClient stalled(calls.options());
		stalled.ask("ft_batch", calls.edit());
		standStill(test, calls, [&stalled]() { stalled.server().signal(SIGTERM); });
		test.same("SIGTERM ends the server while an edit gets no time", stalled.server().ending(5).signal, SIGTERM);
		leavesNothing(test, "SIGTERM", calls);
	}

	void cancelledWithoutTime(testCase& test) {
		const endlessCalls calls(test);
		mcpClient stalled(calls.options());
		stalled.ask("ft_batch", calls.edit());
		standStill(test, calls, [&stalled]() { stalled.cancel(); });
		leavesNothing(test, "a cancelled call", calls);
	}

	void ignoredSignals(testCase& test) {
		const endlessCalls calls(test);
		mcpClient ignoring({"sh", "-c", "trap \"\" HUP TERM; exec \"$0\"", builtPrograms::path("ft-mcp")}, calls.options());
		ignoring.ask("ft_exec", serverChecks::programCall("python3",
			{"-c", "import os, time; open(\"sleeper\", \"w\").write(str(os.getpid())); time.sleep(0.5); print(\"done\")"}));
		test.check("a program runs under nohup", calls.comesToRun());
		ignoring.server().signal(SIGHUP);
		ignoring.server().signal(SIGTERM);
		const mcpClient::reply answer = ignoring.answer();
		test.check("a signal the server ignores stays ignored", answer.says("done"), answer.text);
	}

	const testGroup GROUP("server", {{"a server ended during a program", duringAProgram},
		{"a server ended during an edit", duringAnEdit}, {"a server ended while an edit gets no time", endedWithoutTime},
		{"a call taken back while an edit gets no time", cancelledWithoutTime},
		{"signals a server ignores", ignoredSignals}});
}
