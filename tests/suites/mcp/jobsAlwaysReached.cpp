// ft_job: every job on disk is found, stopped and forgotten, wherever it runs and whoever started it.
#include "files.h"
#include "mcpSuite.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <unistd.h>

namespace {
	using mcpSuite::stateHome;

	const std::string WAIT = "import time; time.sleep(60)";
	const Json WAITING = Json::list({"-c", WAIT});

	mcpClient::reply call(mcpClient& server, const std::string& action, const Json::Object& arguments) {
		return server.call("ft_job", Json::object({{"action", action}}).with(arguments));
	}

	mcpClient::reply start(mcpClient& server, const std::string& id, const std::string& base, const Json& arguments) {
		return call(server, "start", {{"base", base}, {"command", "python3"}, {"args", arguments}, {"id", id}});
	}

	// Lists the job, stops it and forgets it, with what each call is to say.
	void reachesJob(testCase& test, const std::string& where, mcpClient& server, const std::string& base) {
		const mcpClient::reply listed = call(server, "status", {{"base", base}});
		test.check("status lists a job " + where, listed.says("1 job: 1 running, 0 ended"), listed.text);
		const mcpClient::reply stopped = call(server, "stop", {{"base", base}, {"id", "web"}});
		test.check("stop ends a job " + where, stopped.says("stopped job web: killed by SIGTERM"), stopped.text);
		const mcpClient::reply forgotten = call(server, "clean", {{"base", base}});
		test.check("clean forgets a job " + where, forgotten.says("forgot 1 finished job: web"), forgotten.text);
	}

	void dotFolder(testCase& test) {
		test.makeFolder(".hidden");
		mcpClient server(mcpSuite::serverOptions());
		start(server, "web", test.pathOf(".hidden"), WAITING);
		reachesJob(test, "in a folder whose name begins with a dot", server, test.pathOf(".hidden"));
		test.same("and leaves nothing of it", files::names(stateHome() + "/ft/jobs").value_or(Strings()),
			Json::list({"lock"}));
	}

	void stateFolderOfGlobCharacters(testCase& test) {
		const std::string state = test.pathOf("state [x]*");
		mcpClient server(mcpSuite::serverOptions("", {{"XDG_STATE_HOME", state}}));
		start(server, "web", test.folder(), WAITING);
		reachesJob(test, "kept under a path of glob characters", server, test.folder());
		test.same("and leaves nothing of it", files::names(state + "/ft/jobs").value_or(Strings()), Json::list({"lock"}));
	}

	// The watcher runs on when the server that started it is killed before it has seen the program's pid.
	void serverKilledAtTheStart(testCase& test) {
		const std::string folder = stateHome() + "/ft/jobs/work-1/web";
		const Json command = Json::list({process::find("python3"), "-c", WAIT});
		test.write(folder + "/job.json", Json::object({{"argv", command}, {"display", "python3 wait"},
			{"cwd", test.folder()}, {"started", wallClock::now() - 60}}).plain());
		const startedProgram watcher({builtPrograms::path("ft-mcp"), "--watch-job", folder}, mcpSuite::serverOptions());
		waitFor([&]() { return files::isFile(folder + "/pid"); });
		mcpClient server(mcpSuite::serverOptions());
		const mcpClient::reply kept = call(server, "clean", {{"base", test.folder()}});
		test.check("clean keeps a job that runs", kept.says("kept 1 running: web"), kept.text);
		reachesJob(test, "whose server was killed as it started", server, test.folder());
	}

	void jobsOfOtherFolders(testCase& test) {
		test.makeFolder("work");
		test.makeFolder("other");
		mcpClient server(mcpSuite::serverOptions());
		start(server, "web", test.pathOf("work"), Json::list({"-c", "pass"}));
		const mcpClient::reply status = call(server, "status", {{"base", test.pathOf("other")}});
		test.check("status does not say that an ended job of another folder runs",
			status.says("1 job belongs to other directories, not shown") && !status.says("runs"), status.text);
	}

	void jobThatCannotBeRemoved(testCase& test) {
		if(::geteuid() == 0) return;
		mcpClient server(mcpSuite::serverOptions());
		const Json quick = Json::list({"-c", "pass"});
		start(server, "held", test.folder(), quick);
		start(server, "web", test.folder(), quick);
		const Strings folders = files::matching(stateHome() + "/ft/jobs/*/held");
		if(folders.empty()) test.stop("no job recorded");
		files::setMode(folders[0], 0500);
		const std::string reason = "cannot remove " + folders[0] + ": Permission denied";
		const mcpClient::reply one = call(server, "clean", {{"base", test.folder()}, {"id", "held"}});
		test.check("clean says why it could not forget a job", one.isError && one.says(reason), one.text);
		const mcpClient::reply again = start(server, "held", test.folder(), quick);
		test.check("start says why it could not replace a job", again.isError && again.says(reason), again.text);
		const mcpClient::reply all = call(server, "clean", {{"base", test.folder()}});
		test.check("clean of all forgets the others and names the one it could not", all.isError
			&& all.says("forgot 1 finished job: web") && all.says(reason), all.text);
		const mcpClient::reply left = call(server, "status", {{"base", test.folder()}});
		test.check("the job that could not be removed is still listed",
			left.says("1 job: 0 running, 1 ended") && left.says("held  exited with code 0"), left.text);
		files::setMode(folders[0], 0700);
		const mcpClient::reply last = call(server, "clean", {{"base", test.folder()}, {"id", "held"}});
		test.check("and is forgotten once it can be", !last.isError && last.says("forgot job held"), last.text);
	}

	const testGroup GROUP("mcp", {{"a job in a dot folder", dotFolder},
		{"a state folder of glob characters", stateFolderOfGlobCharacters},
		{"a server killed as it starts a job", serverKilledAtTheStart}, {"jobs of other folders", jobsOfOtherFolders},
		{"a job that cannot be removed", jobThatCannotBeRemoved}});
}
