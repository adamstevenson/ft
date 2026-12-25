// How a run of codeloop ends: by a signal in the middle of a turn or of the tests, and always without a process or a
// temporary file left behind.
#include "loopHome.h"
#include "sandbox.h"

#include <csignal>

namespace {
	bool isThere(testCase& test, const std::string& file) {
		return waitFor([&] { return text::endsWith(test.read(file), "\n"); }, 30);
	}

	bool runs(const std::string& pid) {
		return text::toInteger(pid) > 0 && ::kill(static_cast<pid_t>(text::toInteger(pid)), 0) == 0;
	}

	// Its pid goes into a file of the project.
	std::string sleeping(const std::string& file) {
		return "echo $$ > " + file + "; exec sleep 600";
	}

	struct stoppedRun {
		int exit;
		std::string output;
	};

	// Sends the signal once the file is there.
	stoppedRun stoppedBy(int signal, testCase& test, const loopHome& home, const Strings& options,
		const std::string& file) {
		startedProgram run(home.command(options), {.folder = home.projectFolder(), .isSpokenTo = true});
		if(!isThere(test, file)) test.stop("the run did not come to " + file);
		run.signal(signal);
		const std::string output = run.rest();
		return {run.ending().exit, output};
	}

	void aSignalInATurn(testCase& test) {
		const loopHome home(test);
		test.write("project/check.sh", "#!/bin/sh\necho FAILED; exit 1\n", 0755);
		const Json hanging = Json::object({{"hangs", true}, {"starts", sleeping("left")}});
		home.plays({Json::object({{"says", "first"}}), hanging});
		const stoppedRun run = stoppedBy(SIGINT, test, home, {"--no-sandbox", "--check", "check.sh"}, "log/hanging");
		test.same("Ctrl-C ends it as it ends any program", run.exit, 128 + SIGINT);
		test.check("the last line says so, with what it had cost by then",
			text::contains(run.output, "\ncodeloop: broken off; 2 turns, $0.50 without the last turn; transcript: /"),
			run.output);
		test.check("claude is gone", !runs(text::trim(test.read("log/hanging"))));
		test.check("and so is what it had started",
			isThere(test, "project/left") && !runs(text::trim(test.read("project/left"))));
		home.leavesNoFile("no temporary file is left");
	}

	void stopTheTests(testCase& test, const Strings& options) {
		const loopHome home(test);
		home.plays({Json::object()});
		Strings all = {"--check", sleeping("testing")};
		all.insert(all.end(), options.begin(), options.end());
		const stoppedRun run = stoppedBy(SIGTERM, test, home, all, "project/testing");
		test.same("so does SIGTERM while the tests run", run.exit, 128 + SIGTERM);
		test.check("and that turn has its price", text::contains(run.output, "codeloop: broken off; 1 turn, $0.50; "),
			run.output);
		test.check("the tests are gone", !runs(text::trim(test.read("project/testing"))));
		home.leavesNoFile("no temporary file is left");
	}

	void aSignalInTheTests(testCase& test) {
		stopTheTests(test, {"--no-sandbox"});
	}

	void aSignalInTheSandbox(testCase& test) {
		if(sandbox::missing().empty()) stopTheTests(test, {});
	}

	void whatIsLeftRunning(testCase& test) {
		const loopHome home(test);
		home.plays({Json::object({{"starts", sleeping("server")}})});
		const std::string check = "[ -s server ] || sleep 1; (" + sleeping("other") + ") > /dev/null 2>&1 & exit 0";
		test.same("a run that ends well", home.run({"--no-sandbox", "--check", check}).exit, 0);
		for(const std::string name : {"project/server", "project/other"}) {
			test.check(name + " was stopped with it", !runs(text::trim(test.read(name))));
		}
		home.leavesNoFile("no temporary file is left");
	}

	// A codeloop of the test's own, since the one it starts is the ft-mcp beside it.
	std::string codeloopBeside(testCase& test, const std::string& server) {
		test.write("own/codeloop", files::read(builtPrograms::path("codeloop")).value_or(""), 0755);
		test.write("own/ft-mcp", "#!/bin/sh\n" + server + "\n", 0755);
		return test.pathOf("own/codeloop");
	}

	void aSignalAtTheStart(testCase& test) {
		const loopHome home(test);
		const std::string program = codeloopBeside(test, "mkdir \"$TMPDIR/scratch\"; " + sleeping("starting"));
		startedProgram run({program, "task"},
			{.folder = home.projectFolder(), .isSpokenTo = true, .keepsErrors = true});
		if(!isThere(test, "project/starting")) test.stop("ft-mcp was not started");
		run.signal(SIGTERM);
		run.rest();
		test.same("SIGTERM ends it while ft-mcp starts", run.ending().exit, 128 + SIGTERM);
		test.same("and it says so", run.errors(), "codeloop: broken off before the first turn\n");
		test.check("ft-mcp is gone", !runs(text::trim(test.read("project/starting"))));
		home.leavesNoFile("and so are its temporary files");
		test.check("there is no transcript of nothing", !files::exists(test.pathOf("home/.local")));
	}

	void aServerWithoutAnAnswer(testCase& test) {
		const loopHome home(test);
		const std::string program = codeloopBeside(test, "exit 3");
		test.answers("an ft-mcp that says nothing is told with its exit code",
			programAnswer::of({program, "task"}, {.folder = home.projectFolder()}), 1,
			"codeloop: ft-mcp does not start: it gave no answer; its exit code is 3");
	}

	void foldersThatRefuse(testCase& test) {
		const loopHome home(test);
		home.plays({Json::object()});
		const std::string check = "cd \"$TMPDIR\" && mkdir cache && touch cache/file && chmod 555 cache";
		const programAnswer run = home.run({"--no-sandbox", "--check", check});
		test.check("a temporary folder closed to writing is no complaint", run.exit == 0 && run.errors.empty(),
			run.all());
		home.leavesNoFile("and it goes like any other");
	}

	void aTaskFromStdin(testCase& test) {
		const loopHome home(test);
		home.plays({Json::object()});
		const std::string task = "first line\n" + text::repeat("a long one \"quoted\" ", 20000) + "\nlast line";
		const programAnswer run = programAnswer::of(home.command({"--no-sandbox"}, "-"),
			{.input = task, .folder = home.projectFolder()});
		test.check("a task longer than a command line can be comes from stdin", run.exit == 0
			&& home.messages() == Strings{task}, run.all());
	}

	const testGroup GROUP("codeloop", {{"a signal in a turn", aSignalInATurn},
		{"a signal in the tests", aSignalInTheTests}, {"a signal in the sandbox", aSignalInTheSandbox},
		{"a signal at the start", aSignalAtTheStart}, {"a server without an answer", aServerWithoutAnAnswer},
		{"folders that refuse", foldersThatRefuse}, {"what is left running", whatIsLeftRunning},
		{"a task from stdin", aTaskFromStdin}});
}
