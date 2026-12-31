// What ft_job tells of a long log, what is left of a job once it is stopped, and a start that is taken back.
#include "files.h"
#include "openDescriptor.h"
#include "process.h"
#include "regex.h"
#include "serverChecks.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <csignal>
#include <fcntl.h>
#include <sys/file.h>

using serverChecks::atHome;
using serverChecks::programCall;

namespace {
	// More than a command line is shown of, in a word that the shown part ends within.
	constexpr long long LONG_WORD = 2000;

	Json jobCall(const std::string& action, const std::string& id, const Json& more = Json::object()) {
		return Json::object({{"action", action}, {"id", id}}).with(more);
	}

	Json pythonJob(const std::string& id, const std::string& code) {
		return jobCall("start", id, programCall("python3", {"-c", code}));
	}

	std::string jobsFolder() {
		return process::environmentValue("XDG_STATE_HOME") + "/ft/jobs";
	}

	// The folder of the only job of that name.
	std::string folderOf(testCase& test, const std::string& id) {
		const Strings folders = files::matching(jobsFolder() + "/*/" + id);
		if(folders.size() != 1) test.stop("no folder of the job " + id);
		return folders[0];
	}

	bool isRunning(const testCase& test, long long pid) {
		const std::string status = test.read("/proc/" + std::to_string(pid) + "/stat");
		return !status.empty() && !text::contains(status, ") Z ");
	}

	// The pid that a program leaves in a file, which it has to move there whole.
	long long pidIn(testCase& test, const std::string& file) {
		if(!waitFor([&]() { return files::isFile(test.pathOf(file)); })) test.stop("no program wrote " + file);
		const long long pid = text::toInteger(test.read(file));
		if(pid <= 0) test.stop(file + " holds no pid");
		return pid;
	}

	void endLeftOver(const testCase& test, long long pid) {
		if(isRunning(test, pid)) ::kill(static_cast<pid_t>(pid), SIGKILL);
	}

	void longLog(testCase& test) {
		mcpClient server(atHome(test));
		server.call("ft_job", pythonJob("long", "for n in range(1, 701): print(('row %d ' % n).ljust(100, '.'))"));
		const mcpClient::reply log = server.call("ft_job", jobCall("log", "long", Json::object({{"lines", 600}})));
		test.check("a log too long for one answer ends with its newest line", log.says("\nrow 700 ."), log.text);
		test.check("and leaves out older ones", !log.says("\nrow 101 .") && log.says(": 700 new lines\n"), log.text);
		const std::optional<regex::match> note = regex::first(
			"~^note: only the last (\\d+) of 700 lines fit in this answer; (\\S+/output\\.log) has the rest$~m", log.text);
		if(!note) test.stop("no note on the lines left out: " + log.text.substr(log.text.size() - 500));
		test.same("the note counts the lines shown", text::toInteger((*note)[1]), text::countOf(log.text, "\nrow "));
		test.check("and names the log", files::isFile((*note)[2]), (*note)[2]);
		test.check("no second note counts others", !log.says("showing the last"), log.text);
		test.check("the answer is about as long as one may be", log.text.size() > 35000 && log.text.size() <= 40000,
			std::to_string(log.text.size()));
	}

	void shortLog(testCase& test) {
		mcpClient server(atHome(test));
		server.call("ft_job", pythonJob("short", "for n in range(1, 31): print('row', n)"));
		const mcpClient::reply log = server.call("ft_job", jobCall("log", "short", Json::object({{"lines", 20}})));
		test.check("a log that fits shows as many lines as were asked for", !log.says("\nrow 10\n") && log.says("\nrow 11\n")
			&& log.says("\nrow 30\n") && log.says("note: showing the last 20 of them; "), log.text);
	}

	void withoutGrace(testCase& test) {
		mcpClient server(atHome(test));
		server.call("ft_job", pythonJob("deaf", "import os, signal, time; signal.signal(signal.SIGTERM, signal.SIG_IGN); "
			"open('own', 'w').write(str(os.getpid())); os.rename('own', 'deaf'); time.sleep(60)"));
		const long long pid = pidIn(test, "deaf");
		const mcpClient::reply stopped = server.call("ft_job", jobCall("stop", "deaf", Json::object({{"grace", 0}})));
		test.check("a stop with grace 0 sends KILL to a job that ignores TERM",
			text::startsWith(stopped.text, "stopped job deaf: killed by SIGKILL"), stopped.text);
		test.check("and the job is gone", !isRunning(test, pid), stopped.text);
		endLeftOver(test, pid);
	}

	// The shell ends at once, so its sleep is no longer under the job.
	void childOfAnEndedShell(testCase& test) {
		mcpClient server(atHome(test));
		server.call("ft_job", pythonJob("parent", "import subprocess, time; "
			"subprocess.run(['sh', '-c', 'sleep 60 & echo $! > started; mv started orphan']); time.sleep(60)"));
		const long long orphan = pidIn(test, "orphan");
		test.check("a child runs whose own parent has ended", isRunning(test, orphan));
		const mcpClient::reply stopped = server.call("ft_job", jobCall("stop", "parent"));
		test.check("it ends with the job", !isRunning(test, orphan), stopped.text);
		test.check("the stop is said to be done, with how the job ended", regex::matches(
			"~^stopped job parent: killed by SIGTERM after \\S+; done, no need to check\n~", stopped.text), stopped.text);
		test.check("and the watcher, which recorded that, was not signaled", !stopped.says("--watch-job"), stopped.text);
		endLeftOver(test, orphan);
	}

	// An orphan of the job starts another process when it is asked to end.
	void leftRunning(testCase& test) {
		test.write("orphan.py", "import os, signal, subprocess, time\n"
			"def leave(number, frame):\n"
			"\their = subprocess.Popen(['sleep', '60'])\n"
			"\topen('left', 'w').write(str(heir.pid))\n"
			"\tos.rename('left', 'heir')\n"
			"\tos._exit(0)\n"
			"signal.signal(signal.SIGTERM, leave)\n"
			"open('own', 'w').write(str(os.getpid()))\n"
			"os.rename('own', 'orphan')\n"
			"time.sleep(60)\n");
		mcpClient server(atHome(test));
		server.call("ft_job", pythonJob("heirs", "import subprocess, time; "
			"subprocess.run(['sh', '-c', 'python3 orphan.py &']); time.sleep(60)"));
		pidIn(test, "orphan");
		const mcpClient::reply stopped = server.call("ft_job", jobCall("stop", "heirs"));
		const long long heir = pidIn(test, "heir");
		const std::string verdict = text::split("\n", stopped.text)[0];
		test.check("a stop that leaves a process of the job running names it", isRunning(test, heir)
			&& text::contains(verdict, "1 of its processes still runs: pid " + std::to_string(heir) + " sleep 60"), stopped.text);
		test.check("and is not said to be done", !text::contains(verdict, "no need to check"), verdict);
		endLeftOver(test, heir);
	}

	// Another server that reads the log holds the lock and moves the cursor.
	void logReadTwice(testCase& test) {
		mcpClient server(atHome(test));
		server.call("ft_job", pythonJob("twice", "print('only once')"));
		const std::string folder = folderOf(test, "twice");
		{
			const openDescriptor lock(::open((jobsFolder() + "/lock").c_str(), O_RDWR | O_CLOEXEC));
			if(lock.get() < 0 || ::flock(lock.get(), LOCK_EX) != 0) test.stop("the lock cannot be held");
			server.ask("ft_job", jobCall("log", "twice"));
			test.check("a log waits for the server that is reading it", server.nextReply(1).isNull());
			test.write(folder + "/cursor", std::to_string(files::size(folder + "/output.log")));
		}
		const mcpClient::reply log = server.answer();
		test.check("and shows no line that the other has shown", log.says("no new output from job twice")
			&& !log.says("only once"), log.text);
	}

	// A folder in the way of the new cursor fails the write as a full disk does.
	void unwrittenCursor(testCase& test) {
		mcpClient server(atHome(test));
		server.call("ft_job", pythonJob("full", "print('first\\nsecond')"));
		const std::string folder = folderOf(test, "full");
		test.write(folder + "/cursor", "6");
		test.makeFolder(folder + "/cursor.tmp");
		const mcpClient::reply log = server.call("ft_job", jobCall("log", "full"));
		test.check("a log whose place cannot be kept is shown", !log.isError && log.says("1 new line\nsecond"), log.text);
		test.check("with a note that it will be shown again", log.says("\nnote: the next log shows these lines again, as ")
			&& log.says("/cursor cannot be written: "), log.text);
		test.same("the place kept before stays", test.read(folder + "/cursor"), "6");
	}

	void unknownEnding(testCase& test) {
		const Json lost = Json::object({{"argv", Json::list({"true"})}, {"display", "true"}, {"cwd", test.folder()},
			{"started", wallClock::now() - 9000}, {"pid", 4194303}, {"startTicks", 1}});
		test.write(jobsFolder() + "/elsewhere/lost/job.json", lost.plain());
		mcpClient server(atHome(test));
		const mcpClient::reply status = server.call("ft_job", jobCall("status", "lost"));
		test.same("a job whose ending is unknown is given no reason for that", text::split("\n", status.text)[0],
			"job lost: gone; how it ended was not recorded");
	}

	void longCommand(testCase& test) {
		const std::string word = text::repeat("x", LONG_WORD);
		mcpClient server(atHome(test));
		const mcpClient::reply started = server.call("ft_job",
			jobCall("start", "wordy", programCall("python3", {"-c", "pass", word})));
		const std::string shown = "python3 -c pass xxx";
		test.check("a start shows the beginning of a long command", started.says("): " + shown)
			&& started.says("…; exited with code 0") && started.text.size() < LONG_WORD, started.text);
		const mcpClient::reply listed = server.call("ft_job", Json::object({{"action", "status"}}));
		test.check("and so does the list", listed.says(shown) && listed.text.size() < LONG_WORD, listed.text);
		const mcpClient::reply status = server.call("ft_job", jobCall("status", "wordy"));
		test.check("the status of one job shows all of it", status.says(word), status.text);
	}

	void startTakenBack(testCase& test) {
		mcpClient server(atHome(test));
		server.ask("ft_job", pythonJob("unwanted", "import os, subprocess, time; "
			"subprocess.run(['sh', '-c', 'sleep 60 & echo $! > started; mv started orphan']); "
			"open('own', 'w').write(str(os.getpid())); os.rename('own', 'job'); time.sleep(60)"));
		const long long pid = pidIn(test, "job");
		server.cancel();
		const long long orphan = pidIn(test, "orphan");
		test.check("a job ends whose start is taken back", waitFor([&]() { return !isRunning(test, pid); }));
		test.check("with what it had started", waitFor([&]() { return !isRunning(test, orphan); }));
		test.check("its folder goes", waitFor([]() { return files::matching(jobsFolder() + "/*/unwanted").empty(); }));
		const mcpClient::reply listed = server.call("ft_job", Json::object({{"action", "status"}}));
		test.check("and it is forgotten", text::startsWith(listed.text, "no jobs"), listed.text);
		endLeftOver(test, pid);
		endLeftOver(test, orphan);
	}

	const testGroup GROUP("server", {{"a job's log too long for one answer", longLog},
		{"a job's log that fits", shortLog}, {"a job stopped without grace", withoutGrace},
		{"a job with a child of an ended shell", childOfAnEndedShell}, {"a job's process left by a stop", leftRunning},
		{"a job's log read by two servers", logReadTwice}, {"a job's log on a full disk", unwrittenCursor},
		{"a job whose ending is unknown", unknownEnding}, {"a job with a long command", longCommand},
		{"a job whose start is taken back", startTakenBack}});
}
