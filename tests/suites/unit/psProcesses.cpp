// ft ps: the processes a pattern or a pid names.
#include "answerWords.h"
#include "fakeServers.h"
#include "regex.h"
#include "standInProcess.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	using namespace answerWords;

	void byPattern(testCase& test) {
		const std::string marker = "ft-ps-marker-" + std::to_string(::getpid());
		const startedProgram sleeper = standInProcess::waiting({marker});
		const programAnswer listed = test.ft({"ps", "--pattern", marker});
		const std::string row = "~^\\s*" + sleeper.pidText() + "\\s+" + std::to_string(::getpid())
			+ R"(\s+[SR]\s+\d+s\s+\d+s\s+[\d.]+(?:B|KB|MB)\s+\d\d:\d\d:\d\d\s+\S+ -c read line )" + marker + "$~m";
		test.check("ps lists a matching process with its parent, state, age, CPU, memory and start time",
			regex::matches(row, listed.output) && listed.says("PARENT"), listed.all());
		test.check("ps leaves out itself and the processes that started it",
			text::startsWith(listed.output, "1 process matching"), listed.all());
		const programAnswer detailed = test.ft({"ps", "--pattern", marker, "--detail"});
		test.check("ps --detail adds the working directory, threads and children from /proc",
			regex::matches("~^\\s+cwd /~m", detailed.output) && regex::matches("~^\\s+threads 1$~m", detailed.output)
			&& regex::matches("~^\\s+children none$~m", detailed.output), detailed.all());
		const programAnswer clipped = test.ft({"ps", "--pattern", marker, "--clip", "12"});
		test.check("ps --clip cuts the command line", !text::contains(clipped.rows(), marker) && clipped.says("…"),
			clipped.all());

		const programAnswer absent = test.ft({"ps", "--tree", "--pattern", "absent-" + marker});
		test.check("ps --tree --pattern never answers with its own call, whose command line holds the pattern",
			absent.exit == 2 && text::contains(absent.all(), "without tree, the pattern is tried on every process"),
			absent.all());
		const programAnswer none = test.ft({"ps", "--pattern", "no-such-process-" + std::to_string(::getpid())});
		test.check("ps exits 2 when no process matches", none.exit == 2, none.all());
	}

	// The patterns are tried on every process of the machine, so they hold to the whole of a text: the digits alone also
	// stand in command lines that are none of this test's.
	void byPid(testCase& test) {
		const startedProgram sleeper = standInProcess::waiting({"ft-ps-by-pid"});
		const std::string pid = sleeper.pidText();
		const std::string pattern = "^" + pid + "$|^999999999$";
		const programAnswer named = test.ft({"ps", "--pattern", pattern});
		test.check("ps --pattern of pids lists the process whose pid it names, labelled so",
			text::startsWith(named.output, "1 process matching " + pattern + " (0 by argv, 1 by pid)")
			&& named.says("[matched pid]"), named.all());
		const std::string start = "^" + text::part(pid, 0, -1) + "(?=" + pid.back() + "$)";
		const programAnswer started = test.ft({"ps", "--pattern", start});
		test.check("... and only a whole pid: the start of one matches nothing", started.exit == 2, started.all());
		const programAnswer tree = test.ft({"ps", "--tree", "--pattern", pid});
		test.check("ps --tree --pattern finds a process of this session by its pid",
			regex::matches("~^\\s+" + pid + "\\s~m", tree.output), tree.all());
	}

	// The sockets come from the kernel, beside a command line that names another port.
	void listeningSockets(testCase& test) {
		startedProgram listener([]() {
			const loopbackSocket tcp;
			const loopbackSocket udp({.isUdp = true});
			const std::string places = tcp.place() + " " + udp.place() + "\n";
			if(::write(STDOUT_FILENO, places.data(), places.size()) < 0) return 1;
			wallClock::sleep(60);
			return 0;
		}, {.isSpokenTo = true});
		const Strings places = text::split(" ", listener.line().value_or(""));
		if(places.size() != 2) test.stop("the listener has no sockets");
		const std::string port = text::split(":", places[0]).back();
		const startedProgram claimer = standInProcess::waiting({"--", "--role", "legacy", "--port", port});

		const programAnswer listening = test.ft({"ps", "--pid", listener.pidText(), "--detail"});
		test.check("ps detail lists the TCP and UDP sockets a process listens on", listening.exit == 0
			&& regex::matches("~^\\s+listens on " + regex::quoted(places[0] + " (tcp), " + places[1] + " (udp)") + "$~m",
			listening.output), listening.all());
		const programAnswer claiming = test.ft({"ps", "--pid", claimer.pidText(), "--detail"});
		test.check("ps detail says a process listens on nothing, and who holds the port its command line names",
			claiming.exit == 0 && regex::matches("~^\\s+listens on nothing; port " + port
			+ ", named in its command line, is held by pid " + listener.pidText() + " \\(~m", claiming.output), claiming.all());
	}

	const testGroup GROUP("unit", {{"ps by a pattern", byPattern}, {"ps by a pid", byPid},
		{"ps shows sockets", listeningSockets}});
}
