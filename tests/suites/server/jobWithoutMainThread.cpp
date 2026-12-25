// A job whose main thread has ended runs on in its other threads, and can be stopped.
#include "files.h"
#include "regex.h"
#include "serverChecks.h"
#include "testEnvironment.h"

using serverChecks::atHome;
using serverChecks::programCall;

namespace {
	const std::string LEAVING_A_THREAD = "import ctypes, threading, time\n"
		"threading.Thread(target=time.sleep, args=(60,)).start()\n"
		"ctypes.CDLL(None).pthread_exit(None)";

	std::string stateOf(const std::string& pid) {
		return files::read("/proc/" + pid + "/stat").value_or("");
	}

	void stopped(testCase& test) {
		mcpClient server(atHome(test));
		const mcpClient::reply started = server.call("ft_job", Json::object({{"action", "start"}, {"id", "lead"}})
			.with(programCall("python3", {"-c", LEAVING_A_THREAD})));
		const std::optional<regex::match> named = regex::first("~\\(pid (\\d+)\\)~", started.text);
		if(!named) test.stop("no job started: " + started.text);
		const std::string pid = (*named)[1];
		const bool hasLeft = waitFor([&pid]() { return text::contains(stateOf(pid), ") Z "); }, 20);
		test.check("the main thread of the job ends", hasLeft, stateOf(pid));
		const mcpClient::reply status = server.call("ft_job", Json::object({{"action", "status"}, {"id", "lead"}}));
		test.check("a job whose main thread has ended still runs", status.says("running") && !status.says("gone"),
			status.text);
		const mcpClient::reply stop = server.call("ft_job",
			Json::object({{"action", "stop"}, {"id", "lead"}, {"grace", 1}}));
		test.check("and is stopped", !stop.says("not running")
			&& waitFor([&pid]() { return !files::exists("/proc/" + pid + "/task"); }), stop.text);
	}

	const testGroup GROUP("server", {{"job without its main thread", stopped}});
}
