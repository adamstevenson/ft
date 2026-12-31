// The watcher of a job: that it says why it did not start, and records a pid and an ending when that is hard to do.
#include "files.h"
#include "mcpSuite.h"
#include "testEnvironment.h"
#include "wallClock.h"

namespace {
	using mcpSuite::stateHome;

	// Runs until the test makes a file named go.
	const std::string WAITS_FOR_GO = "while [ ! -e go ]; do sleep 0.05; done; exit 3";

	mcpClient::reply call(mcpClient& server, const std::string& action, const Json::Object& arguments) {
		return server.call("ft_job", Json::object({{"action", action}}).with(arguments));
	}

	mcpClient::reply startQuick(mcpClient& server, const std::string& base) {
		return call(server, "start", {{"base", base}, {"id", "web"}, {"command", "python3"},
			{"args", Json::list({"-c", "pass"})}});
	}

	void watcherThatCannotStart(testCase& test) {
		const std::string program = test.pathOf("ft-mcp");
		if(!files::copy(builtPrograms::path("ft-mcp"), program) || !files::setMode(program, 0755)) {
			test.stop("cannot copy ft-mcp: " + files::lastProblem());
		}
		mcpClient server({program}, mcpSuite::serverOptions());
		server.toolNames();
		if(!files::removeFile(program)) test.stop("cannot remove the copy: " + files::lastProblem());
		const double before = wallClock::preciseNow();
		const mcpClient::reply started = startQuick(server, test.folder());
		const double took = wallClock::preciseNow() - before;
		test.check("start says why the watcher of a job could not be started", started.isError
			&& started.says("could not start the watcher: cannot run " + program + ": No such file or directory"),
			started.text);
		test.check("and says so at once", took < 4, text::format("%.2f seconds", took));
		const mcpClient::reply status = call(server, "status", {{"base", test.folder()}, {"id", "web"}});
		test.check("the job is not left as one that is starting",
			status.says("job web: exited with code 127") && status.says("could not start the watcher"), status.text);
		const mcpClient::reply again = startQuick(server, test.folder());
		test.check("so another of its name can be started", again.says("could not start the watcher"), again.text);
	}

	// A job's folder as start makes it, for a watcher that the test itself starts.
	std::string storedJob(testCase& test, const std::string& script) {
		const std::string folder = stateHome() + "/ft/jobs/work-1/web";
		test.write(folder + "/job.json", Json::object({{"argv", Json::list({"/bin/sh", "-c", script})},
			{"display", "sh script"}, {"cwd", test.folder()}, {"started", wallClock::now()}}).plain());
		return folder;
	}

	startedProgram watcherOf(const std::string& folder) {
		startOptions options = mcpSuite::serverOptions();
		options.keepsErrors = true;
		return startedProgram({builtPrograms::path("ft-mcp"), "--watch-job", folder}, options);
	}

	Json endingIn(const std::string& folder) {
		return Json::parse(files::read(folder + "/ended.json").value_or("")).value;
	}

	// Lets the program of a running watcher go on to its end.
	void endProgram(testCase& test, const std::string& folder) {
		const std::string pid = text::split(" ", files::read(folder + "/pid").value_or(""))[0];
		if(pid.empty()) test.stop("the program has no pid");
		test.write("go", "");
		if(!waitFor([&]() { return !files::exists("/proc/" + pid); })) test.stop("the program does not end");
	}

	void awaitPid(testCase& test, const std::string& folder) {
		if(!waitFor([&]() { return files::isFile(folder + "/pid"); })) test.stop("the program did not start");
	}

	// A folder in the place of a file that is to be written keeps even root from writing it.
	void pidThatCannotBeWritten(testCase& test) {
		const std::string folder = storedJob(test, "sleep 60; exit 0");
		test.makeFolder(folder + "/pid.tmp");
		startedProgram watcher = watcherOf(folder);
		const process::ending ending = watcher.ending(10);
		test.check("a program whose pid cannot be kept is ended", ending.exit == 1,
			"exit " + std::to_string(ending.exit));
		test.check("the log says why", text::contains(watcher.errors(), "cannot write " + folder + "/pid: ")
			&& text::contains(watcher.errors(), "ended sh script"), watcher.errors());
		test.same("and its ending is recorded", endingIn(folder)["signal"], 9);
	}

	// As on a disk that the job has filled: what is there can be written over, and nothing new can be made.
	void endingWithoutRoom(testCase& test) {
		const std::string folder = storedJob(test, WAITS_FOR_GO);
		startedProgram watcher = watcherOf(folder);
		awaitPid(test, folder);
		test.makeFolder(folder + "/ended.json.tmp");
		endProgram(test, folder);
		test.check("the watcher of a job without room for a new file ends well", watcher.ending(20).exit == 0,
			watcher.errors());
		test.same("the exit code is kept without room for a new file", endingIn(folder)["exit"], 3);
		mcpClient server(mcpSuite::serverOptions());
		const mcpClient::reply status = call(server, "status", {{"base", test.folder()}, {"id", "web"}});
		test.check("and status gives it", status.says("exited with code 3"), status.text);
	}

	void endingWrittenLater(testCase& test) {
		const std::string folder = storedJob(test, WAITS_FOR_GO);
		startedProgram watcher = watcherOf(folder);
		awaitPid(test, folder);
		// Nor is there a file made for the ending before the start.
		for(const std::string& name : files::names(folder).value_or(Strings())) {
			if(!text::isOneOf(name, {"job.json", "pid", "output.log"})) files::removeFile(folder + "/" + name);
		}
		test.makeFolder(folder + "/ended.json");
		endProgram(test, folder);
		wallClock::sleep(0.5);
		if(!files::removeFolder(folder + "/ended.json")) test.stop("cannot make room: " + files::lastProblem());
		test.check("the watcher tries again to record an ending", watcher.ending(20).exit == 0, watcher.errors());
		test.same("and the exit code is kept", endingIn(folder)["exit"], 3);
	}

	void endingOfAReplacedJob(testCase& test) {
		const std::string folder = storedJob(test, WAITS_FOR_GO);
		startedProgram watcher = watcherOf(folder);
		awaitPid(test, folder);
		test.makeFolder(folder + "/ended.json");
		endProgram(test, folder);
		wallClock::sleep(0.3);
		if(!files::rename(folder, folder + "-old")) test.stop("cannot move the job: " + files::lastProblem());
		storedJob(test, WAITS_FOR_GO);
		watcher.ending(20);
		test.check("an ending is not recorded for the next job of the name", !files::exists(folder + "/ended.json"),
			files::read(folder + "/ended.json").value_or(""));
	}

	void folderOfALongName(testCase& test) {
		const std::string base = test.pathOf(text::repeat("n", 250));
		test.makeFolder(base);
		mcpClient server(mcpSuite::serverOptions());
		const mcpClient::reply started = startQuick(server, base);
		test.check("a job starts in a folder with a name of 250 letters",
			!started.isError && started.says("started job web"), started.text);
		const mcpClient::reply status = call(server, "status", {{"base", base}});
		test.check("status lists it", status.says("1 job: 0 running, 1 ended"), status.text);
		const mcpClient::reply cleaned = call(server, "clean", {{"base", base}});
		test.check("and clean forgets it", cleaned.says("forgot 1 finished job: web"), cleaned.text);
	}

	const testGroup GROUP("mcp", {{"a watcher that cannot start", watcherThatCannotStart},
		{"a job's pid that cannot be written", pidThatCannotBeWritten},
		{"a job's ending without room", endingWithoutRoom}, {"a job's ending written later", endingWrittenLater},
		{"the ending of a replaced job", endingOfAReplacedJob}, {"a job in a folder of a long name", folderOfALongName}});
}
