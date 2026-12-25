// Programs that run in the background, across servers, and their logs.
#include "files.h"
#include "process.h"
#include "regex.h"
#include "serverChecks.h"
#include "wallClock.h"

#include <algorithm>
#include <memory>
#include <unistd.h>

using serverChecks::atHome;
using serverChecks::programCall;

namespace {
	Json jobCall(const std::string& action, const std::string& id, const Json& more = Json::object()) {
		return Json::object({{"action", action}, {"id", id}}).with(more);
	}

	void stopJob(mcpClient& server, const std::string& id) {
		server.call("ft_job", jobCall("stop", id, Json::object({{"grace", 1}})));
	}

	void acrossServers(testCase& test) {
		mcpClient server(atHome(test));
		const mcpClient::reply started = server.call("ft_job",
			jobCall("start", "kept", programCall("python3", {"-c", "import time; time.sleep(20)"})));
		test.check("a job starts", text::startsWith(started.text, "started job kept"), started.text);
		mcpClient other(atHome(test));
		other.server().closeInput();
		other.server().ending();
		const mcpClient::reply kept = server.call("ft_job", Json::object({{"id", "kept"}}));
		test.check("a job outlives a server", kept.says("running"), kept.text);
		stopJob(server, "kept");

		const mcpClient::reply whole = server.call("ft_job",
			jobCall("start", "whole", Json::object({{"command", "python3 -c 'print(6 * 7)'"}})));
		test.check("a job takes its command line as one text",
			whole.says("exited with code 0") && whole.says("42"), whole.text);
	}

	// Each server is asked before any has answered.
	Strings startedAtOnce(const testCase& test, const Json& call) {
		std::vector<std::unique_ptr<mcpClient>> servers;
		for(int number = 0; number < 6; number++) {
			servers.push_back(std::make_unique<mcpClient>(atHome(test)));
			servers.back()->toolNames();
		}
		for(const std::unique_ptr<mcpClient>& server : servers) server->ask("ft_job", call);
		Strings answers;
		for(const std::unique_ptr<mcpClient>& server : servers) {
			answers.push_back(regex::replace("~ \\(pid \\d+\\)[\\s\\S]*~", "", server->answer().text));
		}
		std::ranges::sort(answers);
		return answers;
	}

	void startsAtOnce(testCase& test) {
		const Json quick = programCall("python3", {"-c", "pass"}).with(Json::object({{"action", "start"}}));
		for(int time = 1; time <= 3; time++) {
			Strings expected;
			for(int number = 1; number <= 6; number++) {
				expected.push_back("started job python3-" + std::to_string(number));
			}
			test.same("jobs started at once without an id get a number each", startedAtOnce(test, quick), expected);
			mcpClient(atHome(test)).call("ft_job", Json::object({{"action", "clean"}}));
		}
		const Json slow = programCall("python3", {"-c", "import time; time.sleep(20)"});
		const Strings answers = startedAtOnce(test, jobCall("start", "web", slow));
		const Strings started = regex::kept("~^started job web$~", answers);
		const Strings refused = regex::kept("~^ft_job: job web is (running|being started by another call)~", answers);
		test.check("and of those that ask for one id one starts and the others are told", started.size() == 1
			&& refused.size() == 5, text::join("\n", answers));
		mcpClient last(atHome(test));
		stopJob(last, "web");
	}

	// The server waits 0.3 seconds for the end of a job to be written, which would add up for each of many.
	void lostJobs(testCase& test) {
		constexpr int LOST = 60;
		constexpr double SOON_SECONDS = 9;
		mcpClient server(atHome(test));
		server.call("ft_job", jobCall("start", "ended", programCall("python3", {"-c", "pass"})));
		const Strings records = files::matching(process::environmentValue("XDG_STATE_HOME") + "/ft/jobs/*/ended/job.json");
		if(records.empty()) test.stop("no job recorded");
		const std::string folder = files::folderOf(files::folderOf(records[0]));
		const Json lost = Json::object({{"argv", Json::list({"true"})}, {"display", "true"}, {"cwd", test.folder()},
			{"started", wallClock::now() - 9000}, {"pid", 4194303}, {"startTicks", 1}});
		for(int number = 0; number < LOST; number++) {
			test.write(folder + "/lost" + std::to_string(number) + "/job.json", lost.plain());
		}
		const auto [listed, took] = server.timed("ft_job", Json::object({{"action", "status"}}));
		test.same("60 lost jobs are listed", text::countOf(listed.text, "gone; how it ended was not recorded"), LOST);
		test.check("after one wait", took < SOON_SECONDS, std::to_string(took));
		const double started = wallClock::preciseNow();
		for(int time = 0; time < LOST; time++) server.call("ft_job", jobCall("log", "nosuch"));
		const double again = wallClock::preciseNow() - started;
		test.check("and are not waited for again", again < SOON_SECONDS, std::to_string(again));
	}

	void logs(testCase& test) {
		test.write("asks.py", "import sys, time\n"
			"print(\"ready\\nEnter your name: \", end=\"\", flush=True); time.sleep(20)\n");
		mcpClient server(atHome(test));
		server.call("ft_job", jobCall("start", "asks", programCall("python3", {"asks.py"})));
		const std::vector<std::pair<std::string, bool>> logs = {{"1 new line", true}, {"0 new lines", false}};
		for(const auto& [count, isFirst] : logs) {
			const mcpClient::reply log = server.call("ft_job", jobCall("log", "asks"));
			test.check("a log with " + count + " tells of the unfinished one",
				log.says(count) && log.says("\nready\n") == isFirst && log.says("gives whole: Enter your name:"), log.text);
		}
		stopJob(server, "asks");
		const mcpClient::reply ended = server.call("ft_job", jobCall("log", "asks"));
		test.check("a job that ended has finished its line", ended.says("1 new line\nEnter your name:"), ended.text);

		const mcpClient::reply bar = server.call("ft_job", jobCall("start", "bar", programCall("python3",
			{"-c", R"(print("".join("progress %d%%\r" % (n % 100) for n in range(6000)) + "progress done\r", end=""))"})));
		test.check("a progress bar without a line end is output, shown as a terminal ends with it",
			text::endsWith(bar.text, "last output:\nprogress done"), bar.text);
	}

	// The log is the one place that can say why.
	void notStarted(testCase& test) {
		mcpClient server(atHome(test));
		Json call = programCall("python3", {"-c", "pass"});
		if(::geteuid() != 0) {
			test.makeFolder("closed", 0);
			call["base"] = test.pathOf("closed");
			server.call("ft_job", jobCall("start", "outside", call));
			const mcpClient::reply log = server.call("ft_job", jobCall("log", "outside"));
			test.check("a job in a folder nobody may enter says so", log.says("code 126, found but could not be started")
				&& log.says("cannot enter " + test.pathOf("closed") + ": Permission denied"), log.text);
		}
	}

	const testGroup GROUP("server", {{"jobs across servers", acrossServers}, {"jobs started at once", startsAtOnce},
		{"lost jobs", lostJobs}, {"a job that does not start", notStarted}, {"the log of a job", logs}});
}
