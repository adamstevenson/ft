// What ps, kill, service, wait, port, env and limits once left out or got wrong: a pattern that takes too many steps,
// the other holders of a socket, exited processes, and flags that do not go together.
#include "answerWords.h"
#include "fakeServers.h"
#include "files.h"
#include "regex.h"
#include "sessionFake.h"
#include "standInProcess.h"
#include "testCase.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
	using namespace answerWords;

	std::string markerOf(const std::string& what) {
		return "ft-" + what + "-" + std::to_string(::getpid());
	}

	// PCRE gives up on "word aaaa…!" before it comes to the part that matches.
	std::string costlyPattern(const std::string& word) {
		return word + " (a+)+$|" + word + " a+!";
	}

	const std::string COSTLY_END = text::repeat("a", 60) + "!";

	void costlyPatterns(testCase& test) {
		const std::string marker = markerOf("costly");
		startedProgram program = standInProcess::waiting({marker, COSTLY_END});
		const std::string pattern = costlyPattern(marker);
		const std::vector<std::pair<Strings, int>> calls = {{{"ps", "--pattern", pattern}, 2},
			{{"kill", "--pattern", pattern}, 1}, {{"service", "--pattern", pattern}, 2},
			{{"wait", "--process-gone", pattern, "--timeout", "0"}, 2}};
		for(const auto& [command, exit] : calls) {
			test.answers(command[0] + " says that a command line could not be checked", test.ft(command), exit,
				"1 command line could not be checked: the pattern takes too many steps on it");
		}
		test.check("a kill that could not check every command line signals nothing", program.isRunning());
		test.write("app.log", marker + " " + COSTLY_END + "\n");
		test.answers("so does wait for a line",
			test.ft({"wait", "--from-start", "--in", "app.log", "--line", pattern, "--timeout", "0"}), 2,
			"1 line could not be checked: the pattern takes too many steps on it");
	}

	// A socket that this test opened and two copies of it, which hold a connection each, listen on.
	void sharedSockets(testCase& test) {
		const loopbackSocket server;
		const std::string marker = markerOf("worker");
		Strings connections;
		std::vector<startedProgram> workers;
		for(int number = 0; number < 2; number++) {
			startedProgram client([&server]() {
				struct sockaddr_in address = {};
				address.sin_family = AF_INET;
				address.sin_port = htons(static_cast<uint16_t>(server.port()));
				address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
				const int connection = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
				if(::connect(connection, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) != 0) return 1;
				wallClock::sleep(60);
				return 0;
			});
			const int accepted = ::accept4(server.descriptor(), nullptr, nullptr, SOCK_CLOEXEC);
			startedProgram worker({"/bin/sh", "-c", "echo ready; read line", marker},
				{.isSpokenTo = true, .descriptors = {{5, server.descriptor()}, {6, accepted}}});
			worker.line();
			::close(accepted);
			workers.push_back(std::move(client));
			workers.push_back(std::move(worker));
		}
		const programAnswer listed = test.ft({"port", "--connections"});
		test.check("port counts the connections that the processes sharing a socket hold",
			regex::matches("~^tcp\\s+127\\.0\\.0\\.1:" + server.portText() + "\\s+\\d+\\s+1\\s+2\\s~m", listed.output),
			listed.all());
		const programAnswer service = test.ft({"service", "--pattern", marker, "--port", server.portText()});
		test.check("service knows the port of a daemon that was given its socket", service.exit == 0
			&& service.says("listening on 127.0.0.1:" + server.portText())
			&& !service.says("not by the daemon"), service.all());
	}

	void longPidfile(testCase& test) {
		const startedProgram daemon = startedProgram::sleeper({markerOf("pidfile")});
		test.write("server.pid", daemon.pidText() + "\n/var/lib/data\n5432\n");
		const programAnswer run = test.ft({"service", "--pidfile", "server.pid"});
		test.check("service reads the pid from the first line of a pidfile", run.exit == 0
			&& text::startsWith(run.output, "running: pid " + daemon.pidText()), run.all());
	}

	// A process whose child has exited and is never collected.
	startedProgram parentOfZombie() {
		startedProgram parent([]() {
			const pid_t child = ::fork();
			if(child == 0) ::_exit(0);
			const std::string stat = "/proc/" + std::to_string(child) + "/stat";
			waitFor([&]() { return text::contains(files::read(stat).value_or(""), ") Z "); });
			if(::write(STDOUT_FILENO, "ready\n", 6) < 0) return 1;
			wallClock::sleep(60);
			return 0;
		}, {.isSpokenTo = true});
		parent.line();
		return parent;
	}

	void exitedProcesses(testCase& test) {
		const startedProgram parent = parentOfZombie();
		const programAnswer tree = test.ft({"ps", "--tree", "--pid", parent.pidText()});
		test.check("ps --tree marks a process that has exited",
			regex::matches("~^  \\d+ .*\\(exited, not yet collected by its parent\\)$~m", tree.output), tree.all());
		const std::string marker = markerOf("exited");
		// The child ends once its parent is sleep, as a shell may still collect it. ft test cuts long lines, and the
		// folder of the session stands before the count.
		const fakeSession session = fakeSession::running(test, marker, {"test", "sh", "-c",
			"sh -c '(until grep -q sleep /proc/$$/comm; do sleep 0.01; done) & echo $! > left; exec sleep 60' &\n"
			"until grep -qs ') Z ' \"/proc/$(cat left 2> /dev/null)/stat\"; do sleep 0.01; done\n'"
				+ builtPrograms::path("ft") + "' ps --mine | grep -o '[0-9]* more exited.*'; kill $!; exit 1"});
		test.check("ps --mine counts the exited apart", text::contains(session.output,
			" more exited and not yet collected by the parent"), session.report);
	}

	void flagsApart(testCase& test) {
		const std::string own = std::to_string(::getpid());
		const std::vector<std::pair<Strings, Strings>> pairs = {{{"--mine", "--pid", own}, {"--mine", "--pid"}},
			{{"--mine", "--deleted"}, {"--mine", "--deleted"}},
			{{"--tree", "--detail", "--pid", own}, {"--tree", "--detail"}},
			{{"--tree", "--deleted"}, {"--tree", "--deleted"}}, {{"--recursive"}, {"--recursive", "--holding"}}};
		for(const auto& [given, named] : pairs) {
			Strings command = {"ps"};
			command.insert(command.end(), given.begin(), given.end());
			const programAnswer run = test.ft(command);
			test.check("ps refuses " + text::join(" ", named) + " and names both flags", run.exit == 1
				&& hasAll(run.errors, named), run.all());
		}
	}

	void manyOpenFiles(testCase& test) {
		const startedProgram holder([]() {
			for(int number = 0; number < 30; number++) {
				if(::open(("f" + std::to_string(number)).c_str(), O_CREAT | O_WRONLY, 0600) < 0) return 1;
			}
			wallClock::sleep(60);
			return 0;
		});
		waitFor([&]() { return files::exists("f29"); });
		const programAnswer run = test.ft({"ps", "--detail", "--pid", holder.pidText()});
		test.check("ps --detail counts the open files it does not list",
			regex::matches("~\\d+ more files open; ft_ps holding=\\[\"/\"\\] recursive=true pid="
				+ holder.pidText() + " ~", run.output), run.all());
		const programAnswer all = test.ft({"ps", "--recursive", "--pid", holder.pidText(), "--holding", "/"});
		test.check("and the call it names lists them all", hasAll(all.output, {test.pathOf("f0"), test.pathOf("f17"),
			test.pathOf("f29")}), all.all());
	}

	// Its /proc/<pid>/fd is root's alone, as for a process of another user.
	void unknownUse(testCase& test) {
		if(::getuid() == 0) return;
		startedProgram hidden([]() {
			::prctl(PR_SET_DUMPABLE, 0);
			if(::write(STDOUT_FILENO, "ready\n", 6) < 0) return 1;
			wallClock::sleep(60);
			return 0;
		}, {.isSpokenTo = true});
		hidden.line();
		const programAnswer run = test.ft({"limits", "--pid", hidden.pidText()});
		test.check("limits says that it could not count the open files", run.exit == 0
			&& run.says("no limit that could be measured is above 80% in use")
			&& run.says("note: open files in use are not known"), run.all());
	}

	void comparedByPattern(testCase& test) {
		const startedProgram first = startedProgram::sleeper({"ft-env"}, {.environment = Strings{"PATH=/bin", "A=1"}});
		const startedProgram second = startedProgram::sleeper({"ft-env"}, {.environment = Strings{"PATH=/bin", "A=2"}});
		const Strings compare = {"env", "--pid", first.pidText(), "--compare", second.pidText(), "--pattern"};
		const auto comparedBy = [&](const std::string& pattern) {
			Strings command = compare;
			command.push_back(pattern);
			return test.ft(command);
		};
		test.answers("env --compare with a pattern speaks only of the variables it compared", comparedBy("^PATH$"), 2,
			"differ in no variable that matches the pattern (1 variable compared)");
		test.answers("and says when the pattern matches none", comparedBy("^NOPE$"), 2, "matches the pattern");
	}

	void passwordsInside(testCase& test) {
		const startedProgram program = startedProgram::sleeper({"ft-env"}, {.environment = Strings{
			"SOURCE=jdbc:mysql://db/app?user=root&password=hunter2", "ADO=Server=db;User Id=sa;Password=hunter2;",
			"PGOPT=host=db user=x password=hunter2", "HINT=set password=${VAULT} first", "ORDER=sort=name;page=2"}});
		const programAnswer run = test.ft({"env", "--pid", program.pidText()});
		test.check("env masks a password that is a setting inside a value", run.exit == 0 && !run.says("hunter2")
			&& hasAll(run.output, {"SOURCE=[masked", "ADO=[masked", "PGOPT=[masked"}), run.all());
		test.check("and shows a value with other settings", run.says("ORDER=sort=name;page=2"), run.all());
	}

	void missingDisk(testCase& test) {
		test.answers("sys refuses a path that is not there", test.ft({"sys", "--path", "/no/such/folder"}), 1,
			"/no/such/folder");
	}

	const testGroup GROUP("unit", {{"patterns of too many steps", costlyPatterns}, {"sockets handed on", sharedSockets},
		{"a pidfile of several lines", longPidfile}, {"exited processes", exitedProcesses}, {"flags of ps", flagsApart},
		{"many open files", manyOpenFiles}, {"limits that cannot be measured", unknownUse},
		{"env compared by a pattern", comparedByPattern}, {"passwords inside values", passwordsInside},
		{"sys of a missing path", missingDisk}});
}
