// Programs that cannot be stopped or that ask at a terminal, where a program is found, and what is said of its end.
#include "files.h"
#include "mcpClient.h"
#include "process.h"
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <thread>
#include <unistd.h>
#ifdef __linux__
#include <cstddef>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#endif

namespace {
	// Less than the programs here would run, and far more than a call takes that leaves them.
	constexpr double SOON = 15;
	const std::string LONG_SLEEP = "import time; time.sleep(30)";

	// From here on a SIGKILL is refused to this thread and all it starts, as one is that is sent to a program of root.
	// False where the system has no such filter.
	bool refuseKills() {
#ifdef __linux__
		constexpr unsigned int SIGNAL_ARGUMENT = offsetof(struct seccomp_data, args) + sizeof(__u64);
		struct sock_filter steps[] = {
			BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
			BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_kill, 0, 3),
			BPF_STMT(BPF_LD | BPF_W | BPF_ABS, SIGNAL_ARGUMENT),
			BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SIGKILL, 0, 1),
			BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
			BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
		};
		const struct sock_fprog filter = {static_cast<unsigned short>(std::size(steps)), steps};
		return ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0
			&& ::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &filter) == 0;
#else
		return false;
#endif
	}

	// The test's own thread keeps the right to kill.
	void whereKillsAreRefused(const std::function<void()>& work) {
		std::thread([&work]() {
			if(refuseKills()) work();
		}).join();
	}

	bool isGone(pid_t pid) {
		return ::kill(pid, 0) != 0 && errno == ESRCH;
	}

	// "started" and "ended", each with the pid.
	struct toldOf {
		Strings words;
		process::childWatcher watcher = {
			.started = [this](pid_t child) { words.push_back("started " + std::to_string(child)); },
			.ended = [this](pid_t child) {
				if(!isGone(child)) words.push_back("ended " + std::to_string(child));
			}};

		toldOf() = default;
		toldOf(const toldOf&) = delete;
		toldOf& operator=(const toldOf&) = delete;

		bool holds(const std::string& word, pid_t child) const {
			return text::isOneOf(word + " " + std::to_string(child), words);
		}
	};

	process::result leftRunning() {
		return process::run({.command = {"sleep", "30"}, .timeout = 0.1});
	}

	bool endsWhenAsked(pid_t child) {
		return ::kill(child, SIGTERM) == 0 && waitFor([child]() { return process::hasEnded(child); });
	}

	void programLeftRunning(testCase& test) {
		whereKillsAreRefused([&test]() {
			toldOf told;
			process::watchChildren(&told.watcher);
			const double started = wallClock::preciseNow();
			const process::result left = leftRunning();
			const double seconds = wallClock::preciseNow() - started;
			test.check("a program that cannot be stopped does not hold the call", seconds < SOON, std::to_string(seconds));
			test.check("its time was up, and it still runs", left.timedOut && left.stillRuns);
			test.same("so there is no exit code", left.exit, -1);
			test.check("the result names it", told.holds("started", left.pid), text::join(", ", told.words));
			if(!left.stillRuns) return process::watchChildren(nullptr);

			process::run({.command = {"true"}});
			test.check("the watcher is not told that it ended while it runs",
				!isGone(left.pid) && !told.holds("ended", left.pid), text::join(", ", told.words));
			test.check("once it has ended", endsWhenAsked(left.pid));
			process::run({.command = {"true"}});
			test.check("the next run tells the watcher", told.holds("ended", left.pid), text::join(", ", told.words));
			test.check("and collects it", isGone(left.pid));
			process::watchChildren(nullptr);
		});
	}

	void leftByAnEndedCall(testCase& test) {
		whereKillsAreRefused([&test]() {
			toldOf told;
			process::watchChildren(&told.watcher);
			const process::result left = leftRunning();
			process::watchChildren(nullptr);
			test.check("the program was left running", left.stillRuns);
			if(!left.stillRuns) return;
			test.check("one left by a watcher that is gone ends", endsWhenAsked(left.pid));
			test.check("and waits to be collected", !isGone(left.pid));
			std::thread([]() { process::run({.command = {"true"}}); }).join();
			test.check("any thread collects it", isGone(left.pid));
			test.check("and tells nobody", !told.holds("ended", left.pid), text::join(", ", told.words));
		});
	}

	void programStopped(testCase& test) {
		const process::result stopped = process::run({.command = {"sleep", "30"}, .timeout = 0.1});
		test.check("a program that can be stopped is", stopped.timedOut && !stopped.stillRuns && isGone(stopped.pid));
		test.same("and has the exit code of that", stopped.exit, 128 + SIGKILL);
	}

	void saidOfOneLeftRunning(testCase& test) {
		test.write("relay", "#!/bin/sh\nexec sleep 30\n", 0755);
		testEnvironment::set("FTMCP_RS_BINARY", test.pathOf("relay"));
		whereKillsAreRefused([&test]() {
			mcpClient server;
			if(!process::find("python3").empty()) {
				const auto [run, seconds] = server.python(LONG_SLEEP, 1);
				test.check("ft_exec answers when a program cannot be stopped", seconds < SOON, std::to_string(seconds));
				test.check("and says so with its pid", regex::matches("~^KILLED after 1 seconds, but pid \\d+ could not be "
					"stopped and still runs \\([\\d.]+s, timeout 1s\\)~", run.text), run.text);
			}
			const auto [relayed, seconds] = server.timed("ft_rs", Json::object({{"command", "ls"},
				{"dir", test.folder()}, {"timeout", 1}}));
			test.check("ft_rs answers too", seconds < SOON, std::to_string(seconds));
			test.check("and says it in a note", regex::matches("~pid \\d+ could not be stopped and still runs~", relayed.text),
				relayed.text);
		});
	}

	// A test leads its session, so the first terminal it opens is the one of all it starts. Neither end is closed: the
	// loss of the terminal would end the test. False where the system gives none.
	bool openTerminal() {
		const int ours = ::posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
		if(ours < 0 || ::grantpt(ours) != 0 || ::unlockpt(ours) != 0) return false;
		const char* name = ::ptsname(ours);
		if(name == nullptr || ::open(name, O_RDWR | O_CLOEXEC) < 0) return false;
		const int own = ::open("/dev/tty", O_RDWR | O_CLOEXEC);
		if(own < 0) return false;
		return ::close(own) == 0;
	}

	void askingAtTheTerminal(testCase& test) {
		if(process::find("python3").empty()) return;
		const mcpClient::reply led = mcpClient::callAlone("ft_exec", Json::object({{"command", "python3"},
			{"args", Json::list({"-c", "import os; print('own session:', os.getsid(0) == os.getpid())"})},
			{"base", test.folder()}}));
		test.check("a program leads a session, which has no terminal", led.says("own session: True"), led.text);
		if(!openTerminal()) return;
		mcpClient server;
		const auto [run, seconds] = server.python("try:\n\topen('/dev/tty').readline()\nexcept OSError as problem:\n"
			"\tprint('no terminal:', problem.errno)", 5);
		test.check("a program that asks at the terminal ends at once",
			run.says("exit 0 (") && run.says("no terminal: " + std::to_string(ENXIO)), run.text);
		test.check("long before its time is up", seconds < 5, std::to_string(seconds));
	}

	void sessionOfAProgram(testCase& test) {
		if(process::find("python3").empty()) return;
		test.write("claude", "\"$1\"\nexit\n");
		mcpClient server({"/bin/sh", test.pathOf("claude"), builtPrograms::path("ft-mcp")}, {});
		const mcpClient::reply run = server.python("import subprocess\nsubprocess.run(['" + builtPrograms::path("ft")
			+ "', 'ps', '--tree'])", 30).first;
		test.check("an ft that a program starts finds the session above it",
			regex::matches("~\\b" + std::to_string(server.pid()) + "\\b~", run.text), run.text);
	}

	void relativePath(testCase& test) {
		const std::string here = test.folder();
		const std::string other = test.pathOf("other");
		for(const std::string& path : Strings{"tool", "bin/tool", "other/tool", "other/bin/tool", "other/bin/node"}) {
			test.write(path, "#!/bin/sh\necho \"" + path + " $*\"\n", 0755);
		}
		const std::string before = process::environmentValue("PATH");
		struct lookup {
			std::string path;
			std::string name;
			std::string folder;
			std::string found;
		};
		const std::vector<lookup> lookups = {{":/nowhere", "tool", "", here + "/tool"},
			{"/nowhere:", "tool", other, other + "/tool"}, {".", "tool", "", here + "/tool"},
			{"bin", "tool", "", here + "/bin/tool"}, {"bin", "tool", other, other + "/bin/tool"},
			{"bin", "tool", "other", other + "/bin/tool"}, {here + "/bin", "tool", other, here + "/bin/tool"},
			{"bin", "bin/tool", "", "bin/tool"}, {"bin", "bin/tool", other, other + "/bin/tool"},
			{"bin", "none", "", ""}, {"bin", "", "", ""}, {"", "tool", "", ""}};
		for(const lookup& wanted : lookups) {
			testEnvironment::set("PATH", wanted.path);
			test.same("'" + wanted.name + "' from '" + wanted.folder + "' with PATH=" + wanted.path,
				process::find(wanted.name, wanted.folder), wanted.found);
		}
		testEnvironment::set("PATH", "other/bin");
		test.check("a program that is not on PATH where it is to run is not started",
			!process::run({.command = {"tool"}, .folder = other}).started);
		testEnvironment::set("PATH", "bin");
		test.same("one that is there runs", process::run({.command = {"tool", "a"}, .folder = other}).output,
			"other/bin/tool a\n");

		testEnvironment::set("PATH", "bin:" + before);
		const mcpClient::reply run = mcpClient::callAlone("ft_exec", Json::object({{"command", "node"},
			{"args", Json::list({"a"})}, {"base", other}}));
		test.check("ft_exec takes a relative entry from base", run.says("other/bin/node a"), run.text);
	}

	void namedSignals(testCase& test) {
		if(process::find("python3").empty()) return;
		mcpClient server;
		const std::vector<std::pair<int, std::string>> signals = {{5, "SIGTRAP, a trap, often a failed check of its own"},
			{24, "SIGXCPU, its limit of processor time"}, {25, "SIGXFSZ, its limit on the size of a file"},
			{31, "SIGSYS, a forbidden system call"}};
		for(const auto& [number, words] : signals) {
			const std::string signal = std::to_string(number);
			const mcpClient::reply run = server.python("import os, signal\nsignal.signal(" + signal + ", signal.SIG_DFL)\n"
				"os.kill(os.getpid(), " + signal + ")", 30).first;
			const std::string expected = "exit " + std::to_string(128 + number) + ", killed by " + words + " (";
			test.check("a death by signal " + signal + " is named", text::startsWith(run.text, expected), run.text);
		}
	}

	int exitOfBecoming(const std::string& path) {
		return startedProgram([&path]() {
			process::become(path, {"6"});
			if(errno == ENOENT && files::lastProblem() == "No such file or directory") return 3;
			return 4;
		}).ending().exit;
	}

	void scriptWithoutFirstLine(testCase& test) {
		test.write("plain", "exit $1\n", 0755);
		test.write("marked", "#!/bin/sh\nexit $1\n", 0755);
		test.same("a script without #! is run by sh", exitOfBecoming("./plain"), 6);
		test.same("one with it as before", exitOfBecoming("./marked"), 6);
		test.same("a name without a slash is refused", exitOfBecoming("marked"), 3);
		testEnvironment::set("PATH", test.folder() + ":" + process::environmentValue("PATH"));
		test.same("one on PATH too", exitOfBecoming("marked"), 3);

		test.write("bin/node", "echo \"own node $*\"\n", 0755);
		const mcpClient::reply job = mcpClient::callAlone("ft_job", Json::object({{"action", "start"},
			{"command", "bin/node"}, {"args", Json::list({"a"})}, {"base", test.folder()}}));
		test.check("ft_job starts such a script", job.says("own node a"), job.text);
	}

	const testGroup GROUP("support", {{"a program left running", programLeftRunning},
		{"a program left by an ended call", leftByAnEndedCall}, {"a program stopped at its time", programStopped},
		{"what is said of a program left running", saidOfOneLeftRunning},
		{"a program that asks at the terminal", askingAtTheTerminal}, {"the session of a program", sessionOfAProgram},
		{"relative entries of PATH", relativePath}, {"signals by name", namedSignals},
		{"a script without a first line", scriptWithoutFirstLine}});
}
