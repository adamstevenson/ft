// Calls that are taken back: they stop with all they started, and the calls after them go on.
#include "files.h"
#include "regex.h"
#include "serverChecks.h"
#include "testEnvironment.h"
#include "wallClock.h"

using serverChecks::endlessCalls;
using serverChecks::programCall;

namespace {
	const std::string PING = R"({"jsonrpc":"2.0","id":"ping","method":"ping"})";
	const Json SHOW = Json::object({{"file", "two.txt"}});
	// Far less than the calls here last, and more than a busy machine makes of one that is answered at once.
	constexpr double SOON_SECONDS = 15;

	void stoppedCalls(testCase& test) {
		const endlessCalls calls(test);
		test.write("two.txt", "one\ntwo\n");
		const Json slow = Json::object({{"tool", "exec"}}).with(calls.program());
		struct endlessCall {
			std::string running;
			std::string tool;
			Json arguments;
		};
		const std::vector<endlessCall> started = {{"a program", "ft_exec", calls.program()},
			{"an edit", "ft_batch", calls.edit()},
			{"a pipe", "ft_pipe", Json::object({{"steps", Json::list({slow, slow})}})},
			{"a loop", "ft_each", Json::object({{"step", slow}, {"items", Json::list({"a", "b"})}})},
			{"a retry", "ft_retry", Json::object({{"step", slow}, {"timeout", 50}})}};
		mcpClient server(calls.options());
		for(const auto& [running, tool, arguments] : started) {
			calls.forgetLast();
			server.ask(tool, arguments);
			calls.comesToRun();
			const double cancelled = wallClock::preciseNow();
			server.cancel();
			const mcpClient::reply next = server.call("ft_show", SHOW);
			test.check(running + " that is taken back makes way for the next call, whose reply is the only one",
				next.says("2:two") && wallClock::preciseNow() - cancelled < SOON_SECONDS, next.text);
			test.check("and nothing it started runs on", calls.comesToEnd());
			// The next call is answered while this one is still being stopped.
			test.check("or leaves a file", waitFor([&calls]() { return calls.temporaryFiles().empty(); }),
				text::join(" ", calls.temporaryFiles()));
		}
		test.check("an edit taken back is not made", !calls.isEditMade());
	}

	// A program waits for the writes sent before it. It starts as soon as the edit has been stopped, so it is tried
	// several times.
	void callsBehind(testCase& test) {
		const endlessCalls calls(test);
		mcpClient server(calls.options());
		Strings others;
		for(int time = 0; time < 10; time++) {
			calls.forgetLast();
			server.ask("ft_batch", calls.edit());
			server.ask("ft_exec", programCall("python3", {"-c", "import time; time.sleep(0.3); print(\"ran on\")"}));
			calls.comesToRun();
			server.cancel(1);
			const mcpClient::reply answer = server.answer();
			if(!regex::matches("~^exit 0[ ,]~", answer.text) || !answer.says("ran on")) others.push_back(answer.text);
		}
		test.same("a call that waited behind one taken back is not stopped with it", others, Strings{});
	}

	void waitingRetry(testCase& test) {
		test.write("two.txt", "one\ntwo\n");
		mcpClient server(serverChecks::atHome(test));
		const double started = wallClock::preciseNow();
		server.ask("ft_retry", Json::object({{"step", Json::object({{"tool", "grep"}, {"pattern", "absent"},
			{"files", "two.txt"}})}, {"interval", 40}}));
		// Until it has tried once and waits to try again.
		wallClock::sleep(0.3);
		server.cancel();
		server.call("ft_show", SHOW);
		server.server().closeInput();
		const int exit = server.server().ending(SOON_SECONDS).exit;
		test.check("a retry that waits is taken back too, so the server can end",
			exit == 0 && wallClock::preciseNow() - started < SOON_SECONDS, std::to_string(exit));
	}

	// After the second of two archives is listed, the server compares them, for a note.
	void whileAdvised(testCase& test) {
		test.write("two.txt", "one\ntwo\n");
		for(const std::string archive : {"old.tar", "new.tar"}) test.ft({"archive", "create", archive, "two.txt"});
		test.write("ft", "#!/bin/sh\ncase \"$*\" in *'--limit 2000'*) echo > '" + test.pathOf("compares")
			+ "'; exec sleep 20;; esac\nexec '" + builtPrograms::path("ft") + "' \"$@\"\n", 0755);
		mcpClient server(serverChecks::atHome(test, {{"FTMCP_FT_BINARY", test.pathOf("ft")}}));
		server.call("ft_archive", Json::object({{"action", "list"}, {"archive", "old.tar"}}));
		server.ask("ft_archive", Json::object({{"action", "list"}, {"archive", "new.tar"}}));
		test.check("two archives listed are compared", waitFor([&]() { return files::isFile("compares"); }));
		server.cancel();
		const mcpClient::reply next = server.call("ft_show", SHOW);
		test.check("a call taken back while its note is made leaves the server running", next.says("2:two"), next.text);
	}

	void stopOfAJob(testCase& test) {
		test.write("two.txt", "one\ntwo\n");
		test.write("stays.py", "import signal, time\nsignal.signal(signal.SIGTERM, signal.SIG_IGN)\ntime.sleep(60)\n");
		mcpClient server(serverChecks::atHome(test));
		const Json stays = Json::object({{"id", "stays"}});
		const Json start = programCall("python3", {"stays.py"}).with(Json::object({{"action", "start"}}));
		server.call("ft_job", stays.with(start));
		server.ask("ft_job", stays.with(Json::object({{"action", "stop"}, {"grace", 30}})));
		// Until the job has its SIGTERM and is waited for.
		wallClock::sleep(0.3);
		const double cancelled = wallClock::preciseNow();
		server.cancel();
		server.call("ft_show", SHOW);
		const double took = wallClock::preciseNow() - cancelled;
		test.check("a stop taken back does not hold up the next call", took < SOON_SECONDS, std::to_string(took));
		server.call("ft_job", stays.with(Json::object({{"action", "stop"}, {"grace", 0.1}})));
	}

	void beforeItsTurn(testCase& test) {
		const endlessCalls calls(test);
		mcpClient server(calls.options());
		server.ask("ft_batch", calls.edit());
		if(!calls.comesToRun()) test.stop("the edit is not checked");
		server.ask("ft_write", Json::object({{"file", "edited.php"}, {"content", "<?php\n"}, {"force", true}}));
		server.cancel();
		server.write(PING);
		test.same("a ping is answered while a call runs", server.nextReply()["id"], "ping");
		server.cancel(1);
		const mcpClient::reply next = server.call("ft_show", Json::object({{"file", "edited.php"}}));
		test.check("one taken back before its turn never runs", next.says("echo 1;") && !calls.isEditMade(), next.text);
	}

	const testGroup GROUP("server", {{"calls taken back", stoppedCalls}, {"calls behind one taken back", callsBehind},
		{"a retry taken back", waitingRetry}, {"a call taken back while its note is made", whileAdvised},
		{"the stop of a job taken back", stopOfAJob}, {"a call taken back before its turn", beforeItsTurn}});
}
