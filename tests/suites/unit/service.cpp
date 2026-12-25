// ft service: whether a daemon runs, found by its command line, its port or its pidfile.
#include "fakeServers.h"
#include "files.h"
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"

#include <unistd.h>

namespace {
	constexpr int DAEMON_SOCKET = 5;

	// A port that is this test's to its end: the socket that keeps it takes no connections, and daemons listen beside it.
	struct servicePort {
		loopbackSocket kept = loopbackSocket({.listens = false});

		int number() const { return kept.port(); }
		std::string text() const { return kept.portText(); }
	};

	// Runs a program that has a socket listening on the port as descriptor 5 and prints a line once it is ready.
	startedProgram startDaemon(const servicePort& port, const Strings& command) {
		const loopbackSocket socket({.port = port.number()});
		startedProgram daemon(command, {.isSpokenTo = true, .descriptors = {{DAEMON_SOCKET, socket.descriptor()}}});
		daemon.line();
		return daemon;
	}

	std::string markerOf(const std::string& what) {
		return "ft-service-" + what + "-" + std::to_string(::getpid());
	}

	void healthy(testCase& test) {
		const std::string marker = markerOf("marker");
		const servicePort port;
		startedProgram daemon = startDaemon(port, {"/bin/sh", "-c", "echo ready; read line", marker});
		const std::string pid = daemon.pidText();
		test.write("d.pid", pid + "\n");
		test.write("d.log", "first line\nsecond line\nthird line\n");
		const programAnswer run = test.ft({"service", "--pattern", marker, "--port", port.text(), "--pidfile", "d.pid",
			"--log", "d.log", "--lines", "2"});
		test.check("service reports a healthy daemon in one sentence first", run.exit == 0
			&& text::startsWith(run.output, "running: pid " + pid + " (up ")
			&& run.says("listening on 127.0.0.1:" + port.text()), run.all());
		test.check("service checks the pidfile against the running pid", run.says("says " + pid + ": agrees"), run.output);
		test.check("service ends with the last lines of the log", run.says("  second line\n  third line\n")
			&& !run.says("first line"), run.output);
		test.write("stale.pid", "4194000\n");
		const programAnswer stale = test.ft({"service", "--pattern", marker, "--pidfile", "stale.pid"});
		test.check("service flags a pidfile naming a process that is not running", stale.exit == 0 && stale.says("1 problem")
			&& regex::matches("~^note: pidfile .*stale\\.pid says 4194000, which is not running \\(stale\\)~m", stale.output),
			stale.all());
		daemon.stop();
		const programAnswer stopped = test.ft({"service", "--pattern", marker, "--port", port.text()});
		test.check("service exits 2 saying what is not running", stopped.exit == 2
			&& text::startsWith(stopped.output, "not running: no process matches '" + marker + "'")
			&& stopped.says("port " + port.text() + ": nothing listening"), stopped.all());
	}

	// Another program on the port is not the daemon that was asked for by its command line or pidfile.
	void anotherOnPort(testCase& test) {
		const std::string marker = markerOf("marker");
		const servicePort port;
		const startedProgram other = startDaemon(port, {"/bin/sh", "-c", "echo ready; read line"});
		const programAnswer byPattern = test.ft({"service", "--pattern", marker, "--port", port.text()});
		test.check("service does not take another program on the port for the daemon its pattern names", byPattern.exit == 2
			&& text::startsWith(byPattern.output, "not running: no process matches '" + marker + "'; port " + port.text()
				+ " is held by another process: ") && byPattern.says("pid " + other.pidText()), byPattern.all());
		test.write("stale.pid", "4194000\n");
		const programAnswer byPidfile = test.ft({"service", "--pidfile", "stale.pid", "--port", port.text()});
		test.check("nor for the one its pidfile names", byPidfile.exit == 2 && byPidfile.says("not running (stale)")
			&& byPidfile.says("is held by another process"), byPidfile.all());
		const programAnswer byPort = test.ft({"service", "--port", port.text()});
		test.check("service finds a daemon by its port alone", byPort.exit == 0
			&& text::startsWith(byPort.output, "running: pid " + other.pidText()), byPort.all());
	}

	void zombie(testCase& test) {
		// Nothing asks for its ending until this test is over.
		const startedProgram ended([]() { return 0; });
		waitFor([&]() { return text::contains(test.read("/proc/" + ended.pidText() + "/stat"), ") Z "); });
		test.write("zombie.pid", ended.pidText());
		const programAnswer run = test.ft({"service", "--pidfile", "zombie.pid"});
		test.check("service counts a zombie its pidfile names as exited", run.exit == 2
			&& run.says("which has exited (a zombie"), run.all());
	}

	// The socket belongs to a child of the process that the pidfile and the pattern name.
	void heldByChild(testCase& test) {
		const std::string marker = markerOf("wrapper");
		const servicePort port;
		const startedProgram wrapper = startDaemon(port, {"/bin/sh", "-c",
			"exec 3<&0; /bin/sh -c 'echo ready; read line' <&3 & exec 5<&-; wait", marker});
		const std::string pid = wrapper.pidText();
		test.write("wrapper.pid", pid + "\n");
		waitFor([&]() { return !files::linkStatus("/proc/" + pid + "/fd/" + std::to_string(DAEMON_SOCKET)); });
		const std::vector<std::pair<std::string, std::string>> ways = {{"--pattern", marker}, {"--pidfile", "wrapper.pid"}};
		for(const auto& [flag, value] : ways) {
			const programAnswer run = test.ft({"service", flag, value, "--port", port.text()});
			test.check("service " + flag + " counts a port held by a child as the daemon's own", run.exit == 0
				&& text::startsWith(run.output, "running: pid " + pid + " (up ")
				&& run.says("listening on 127.0.0.1:" + port.text() + " (tcp).") && run.says("(+1 child process)"), run.all());
		}
	}

	// The kernel hides the descriptors of a program its user may run but not read.
	void hidden(testCase& test) {
		if(::getuid() == 0) return;
		files::copy("/bin/sh", "hidden");
		files::setMode("hidden", 0111);
		const servicePort port;
		const startedProgram daemon = startDaemon(port, {test.pathOf("hidden"), "-c", "echo ready; read line"});
		const programAnswer run = test.ft({"service", "--port", port.text()});
		test.check("service says a daemon runs whose process it may not see", run.exit == 0
			&& text::startsWith(run.output, "running: listening on 127.0.0.1 (tcp), owner not visible"), run.all());
	}

	void nothingToFind(testCase& test) {
		const programAnswer run = test.ft({"service", "--lines", "3"});
		test.check("service needs a pattern, port or pidfile", run.exit == 1 && run.complains("pattern"), run.errors);
	}

	const testGroup GROUP("unit", {{"service of a daemon", healthy}, {"service and another program", anotherOnPort},
		{"service of a zombie", zombie}, {"service of a wrapper", heldByChild}, {"service of a hidden program", hidden},
		{"service of nothing", nothingToFind}});
}
