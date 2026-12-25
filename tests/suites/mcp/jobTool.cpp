// ft_job: background programs, their logs and how they end, and whose jobs a caller sees.
#include "files.h"
#include "mcpCalls.h"
#include "regex.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <unistd.h>

namespace {
	using mcpCalls::step;
	using mcpSuite::callPipe;
	using mcpSuite::stateHome;

	mcpClient::reply job(const std::string& action, const Json::Object& arguments = {}) {
		return mcpSuite::callTool("ft_job", Json::object({{"action", action}}).with(arguments));
	}

	mcpClient::reply started(const std::string& id, const Json& arguments, const std::string& base) {
		return job("start", {{"base", base}, {"command", "python3"}, {"args", arguments}, {"id", id}});
	}

	// 0 for a job that did not start.
	long long pidOf(const mcpClient::reply& run) {
		const std::optional<regex::match> found = regex::first("~^started job \\S+ \\(pid (\\d+)\\)~", run.text);
		if(!found) return 0;
		return text::toInteger((*found)[1]);
	}

	bool isGone(long long pid) {
		const std::optional<std::string> status = files::read("/proc/" + std::to_string(pid) + "/stat");
		return !status || text::contains(*status, ") Z");
	}

	Strings foldersOf(const std::string& id) {
		return files::matching(stateHome() + "/ft/jobs/*/" + id);
	}

	void writeTicker(testCase& test) {
		test.write("ticker.py", "import time\nfor number in range(1, 601):\n"
			"\tprint(f'tick {number}', flush=True)\n\ttime.sleep(0.1)\n");
	}

	mcpClient::reply startTicker(testCase& test) {
		writeTicker(test);
		return started("ticker", Json::list({"ticker.py"}), test.folder());
	}

	// The next read of the job's log is to find new lines.
	void waitForTicks(testCase& test) {
		const Strings folders = foldersOf("ticker");
		if(folders.empty()) test.stop("the ticker has no folder");
		const std::string log = folders[0] + "/output.log";
		const long long before = files::size(log);
		waitFor([&]() { return files::size(log) > before; });
	}

	void runningJob(testCase& test) {
		mcpClient::reply run = startTicker(test);
		const long long pid = pidOf(run);
		test.check("ft_job start runs a program in the background", !run.isError
			&& regex::matches("~^started job ticker \\(pid (\\d+)\\): python3 ticker\\.py; running after~", run.text), run.text);
		test.check("ft_job keeps its log under XDG_STATE_HOME",
			files::matching(stateHome() + "/ft/jobs/*/ticker/output.log").size() == 1, run.text);
		run = started("ticker", Json::list({"ticker.py"}), test.folder());
		test.check("ft_job refuses a second running job of the same name", run.isError && run.says("running"), run.text);
		run = job("status");
		test.check("ft_job status survives a new server process",
			run.says("ticker") && run.says("running") && run.says("pid " + std::to_string(pid)), run.text);
		run = callPipe(Json::list({step("job", {{"action", "status"}}),
			mcpCalls::tallyOf("^\\S+\\t(\\w+)")}));
		test.check("ft_job status in ft_pipe hands on tab-separated records",
			!run.isError && regex::matches("~^\\s*1\\s+running$~m", run.text) && !run.says("ticker"), run.text);
		run = job("stop", {{"id", "ticker"}});
		test.check("ft_job stop ends the job with TERM and says how it ended",
			!run.isError && text::startsWith(run.text, "stopped job ticker: killed by SIGTERM"), run.text);
		test.check("ft_job stop leaves no process behind", isGone(pid));
		run = job("status", {{"id", "ticker"}});
		test.check("ft_job status names the signal a job died of", run.says("killed by SIGTERM"), run.text);
	}

	void logOfAJob(testCase& test) {
		startTicker(test);
		waitForTicks(test);
		mcpClient::reply run = job("log", {{"id", "ticker"}});
		test.check("ft_job log returns the output so far", !run.isError && run.says("tick 1"), run.text);
		waitForTicks(test);
		run = job("log", {{"id", "ticker"}});
		test.check("ft_job log returns only lines since the last read",
			!run.says("tick 1\n") && regex::matches("~tick \\d+~", run.text), run.text);
		waitForTicks(test);
		run = callPipe(Json::list({step("job", {{"action", "log"}, {"id", "ticker"}}),
			step("grep", {{"pipe", "text"}, {"pattern", "tick"}})}));
		test.check("ft_job log in ft_pipe hands on the new lines themselves",
			!run.isError && regex::matches("~^1:tick \\d+$~m", run.text) && !run.says(":job ticker"), run.text);
		job("stop", {{"id", "ticker"}});
	}

	void refusedProgram(testCase& test) {
		const mcpClient::reply run = job("start",
			{{"base", test.folder()}, {"command", "bash"}, {"args", Json::list({"-c", "true"})}});
		test.check("ft_job refuses a program ft_exec refuses", run.isError && run.says("bash"), run.text);
	}

	void stubbornJob(testCase& test) {
		const std::string ignoresTerm = "import signal, time; signal.signal(signal.SIGTERM, signal.SIG_IGN); time.sleep(30)";
		started("stubborn", Json::list({"-c", ignoresTerm}), test.folder());
		const mcpClient::reply run = job("stop", {{"id", "stubborn"}});
		test.check("ft_job stop with no grace still sends KILL after 3 seconds", !run.isError
			&& text::startsWith(run.text, "stopped job stubborn: killed by SIGKILL")
			&& run.says("by KILL after TERM was not enough in 3s"), run.text);
	}

	void finishedJobs(testCase& test) {
		const Json failing = Json::list({"-c", "print('failing'); raise SystemExit(3)"});
		mcpClient::reply run = started("quick", failing, test.folder());
		test.check("ft_job start reports a program that exits at once",
			!run.isError && run.says("exited with code 3") && run.says("failing"), run.text);
		started("another", failing, test.folder());
		startTicker(test);
		job("stop", {{"id", "ticker"}});
		// The process with the number of this job is another one, started at another time: this test's own.
		const Json command = Json::list({process::find("python3"), "x.py"});
		test.write(stateHome() + "/ft/jobs/elsewhere/reused/job.json", Json::object({{"argv", command},
			{"display", "python3 x.py"}, {"cwd", test.folder()}, {"started", wallClock::now() - 60},
			{"pid", static_cast<long long>(::getpid())}, {"startTicks", 1}}).plain());
		run = job("status", {{"id", "reused"}});
		test.check("ft_job does not mistake a reused pid for its job",
			!run.says("running") && run.says("not recorded"), run.text);
		run = job("clean");
		test.check("ft_job clean forgets finished jobs", !run.isError
			&& text::startsWith(run.text, "forgot 4 finished jobs") && foldersOf("ticker").empty(), run.text);
		run = job("status");
		test.check("ft_job status with no jobs says so", !run.isError && text::startsWith(run.text, "no jobs"), run.text);
	}

	// Such a folder has no form in the job's file, by which a later call would find the job.
	void folderOfOtherBytes(testCase& test) {
		const std::string folder = test.pathOf("caf\xe9");
		test.makeFolder("caf\xe9");
		const mcpClient::reply run = mcpSuite::callTool("ft_job",
			Json::object({{"action", "start"}, {"command", "python3"}, {"args", Json::list({"-c", "pass"})}}), folder);
		test.check("ft_job in a folder whose name is not UTF-8 is refused before anything starts", run.isError
			&& run.says("is not UTF-8 text, so the job cannot be kept")
			&& files::matching(stateHome() + "/ft/jobs/*/*").empty(), run.text);
	}

	// Two sessions, one in each folder, both call their job x: each sees and stops its own.
	void jobsOfTwoFolders(testCase& test) {
		const std::string a = test.pathOf("a");
		const std::string b = test.pathOf("b");
		for(const std::string& folder : {a, b}) test.write(folder + "/wait.py", "import time\ntime.sleep(600)\n");
		mcpClient::reply run = started("x", Json::list({"wait.py"}), a);
		const long long pidOfA = pidOf(run);
		test.check("ft_job starts id x in one directory", !run.isError && text::startsWith(run.text, "started job x (pid ")
			&& pidOfA > 0, run.text);
		run = started("x", Json::list({"wait.py"}), b);
		const long long pidOfB = pidOf(run);
		test.check("ft_job starts id x in another directory while the first runs", !run.isError
			&& text::startsWith(run.text, "started job x (pid ") && pidOfB > 0, run.text);
		run = job("stop", {{"id", "x"}, {"base", b}});
		test.check("ft_job stop from one directory stops that directory's job",
			!run.isError && text::startsWith(run.text, "stopped job x") && isGone(pidOfB), run.text);
		test.check("ft_job stop from one directory leaves the other's job running",
			pidOfA > 0 && files::exists("/proc/" + std::to_string(pidOfA)),
			job("status", {{"id", "x"}, {"base", a}}).text);
		run = job("status", {{"base", a}});
		test.check("ft_job status lists only the caller's directory's jobs", !run.isError
			&& text::startsWith(run.text, "1 job: 1 running, 0 ended")
			&& run.says("note: 1 job belongs to other directories"), run.text);
		run = job("log", {{"id", "x"}, {"base", b + "/.."}});
		test.check("ft_job names both when a parent directory sees two jobs of one id",
			run.isError && run.says("2 jobs are called x"), run.text);
		run = job("status", {{"id", "x"}, {"base", stateHome()}});
		test.check("ft_job names the directory of a job the caller cannot see",
			run.isError && run.says("a job x belongs to"), run.text);
		run = job("stop", {{"id", "x"}, {"base", a}});
		test.check("ft_job stop from the first directory stops its own job",
			!run.isError && text::startsWith(run.text, "stopped job x"), run.text);
	}

	const testGroup GROUP("mcp", {{"a job", runningJob}, {"the log of a job", logOfAJob},
		{"a job of a refused program", refusedProgram}, {"a stubborn job", stubbornJob}, {"finished jobs", finishedJobs},
		{"a job in a folder of other bytes", folderOfOtherBytes}, {"jobs of two folders", jobsOfTwoFolders}});
}
