// ft kill: which processes it ends, which it spares, and what it says of each. Every one here is a child of the test.
#include "answerWords.h"
#include "files.h"
#include "regex.h"
#include "standInProcess.h"
#include "testCase.h"

#include <algorithm>
#include <unistd.h>

namespace {
	using namespace answerWords;

	std::string ownMarker() {
		return "ft-kill-marker-" + std::to_string(::getpid());
	}

	std::string absentPattern() {
		return "no-such-process-" + std::to_string(::getpid());
	}

	void byPattern(testCase& test) {
		const std::string marker = ownMarker();
		startedProgram victim = standInProcess::waiting({marker});
		const std::string pid = victim.pidText();
		const programAnswer dry = test.ft({"kill", "--dry", "--pattern", marker});
		test.check("kill --dry lists what it would end and signals nothing", dry.exit == 0
			&& dry.says("pid " + pid + " would be sent TERM: ") && victim.isRunning(), dry.all());
		const programAnswer killed = test.ft({"kill", "--pattern", marker});
		test.check("kill ends a match with TERM and says how long it took", killed.exit == 0
			&& regex::matches("~^pid " + pid + R"( ended by TERM after \d+\.\ds: .*)" + marker + "~m", killed.output)
			&& !victim.isRunning(), killed.all());
		test.check("kill starts with a count of what it ended", text::startsWith(killed.output, "ended 1 process"),
			killed.output);
		const programAnswer none = test.ft({"kill", "--pattern", absentPattern()});
		test.check("kill exits 2 with a sentence when nothing matches", none.exit == 2 && none.says("no process matches"),
			none.all());
	}

	void ignoredTerm(testCase& test) {
		const std::string marker = ownMarker();
		startedProgram stubborn({"/bin/sh", "-c", "trap '' TERM; echo ready; read line", marker}, {.isSpokenTo = true});
		stubborn.line();
		const programAnswer killed = test.ft({"kill", "--grace", "0.3", "--pattern", marker});
		test.check("kill sends KILL to a process still running after the grace", killed.exit == 0
			&& killed.says("pid " + stubborn.pidText() + " needed KILL") && !stubborn.isRunning(), killed.all());
		test.check("kill names the KILL on its first line and never says no need to check after one",
			text::startsWith(killed.output, "ended 1 process, 1 of them by KILL after TERM was not enough in 0.3s\n"),
			killed.output);
	}

	// The shell that runs the call matches the pattern too, as "pkill -f x" in a script does.
	void sparedOnes(testCase& test) {
		const std::string token = "ft-kill-ancestor-" + std::to_string(::getpid());
		const programAnswer shell = programAnswer::ofShell(text::shellQuoted(builtPrograms::path("ft")) + " kill --pattern "
			+ token + "; echo shell-survived");
		test.check("kill spares the shell that started it and says why",
			regex::matches(R"(~spared ones: pid \d+ spared, an ancestor of this call: ~)", shell.output)
			&& shell.says("shell-survived"), shell.all());
		const programAnswer first = test.ft({"kill", "--dry", "1"});
		test.check("kill spares PID 1 and exits 2 with nothing to end", first.exit == 2
			&& first.says("pid 1 spared, PID 1 (init)"), first.all());
	}

	void mostAtOnce(testCase& test) {
		const std::string marker = ownMarker() + "-crowd";
		startedProgram first = standInProcess::waiting({marker});
		startedProgram second = standInProcess::waiting({marker});
		startedProgram third = standInProcess::waiting({marker});
		const programAnswer refused = test.ft({"kill", "--max", "2", "--pattern", marker});
		test.check("kill refuses a pattern matching more than max and signals nothing", refused.exit == 1
			&& hasAll(refused.errors, {"matches 3 processes", "raise max"}) && first.isRunning() && second.isRunning()
			&& third.isRunning(), refused.all());
		const programAnswer killed = test.ft({"kill", "--max", "3", "--pattern", marker});
		test.check("kill ends every match within max", killed.exit == 0
			&& text::startsWith(killed.output, "ended 3 processes"), killed.all());
	}

	void byPid(testCase& test) {
		startedProgram victim = standInProcess::waiting({ownMarker() + "-bypid"});
		const std::string pid = victim.pidText();
		const programAnswer both = test.ft({"kill", "--pattern", absentPattern(), pid});
		test.check("kill with a pattern and pids ends only a pid that matches the pattern",
			both.exit == 2 && victim.isRunning(), both.all());
		const programAnswer killed = test.ft({"kill", pid});
		test.check("kill ends a process named by pid", killed.exit == 0 && killed.says("pid " + pid + " ended by TERM")
			&& !victim.isRunning(), killed.all());
		const programAnswer absent = test.ft({"kill", "4194000"});
		test.check("kill says plainly that a named pid is not running", absent.exit == 2
			&& absent.says("no process with pid 4194000"), absent.all());
	}

	// The id of a thread of the process that is not its first; '' when it has none.
	std::string threadIdOf(const startedProgram& threaded) {
		Strings ids = files::names("/proc/" + threaded.pidText() + "/task").value_or(Strings());
		std::erase(ids, threaded.pidText());
		if(ids.empty()) return "";
		return ids[0];
	}

	// /proc opens the id of a thread as it does a pid, and a signal to a thread ends its whole process.
	void threadIds(testCase& test) {
		startedProgram threaded({"python3", "-c",
			"import threading, time; threading.Thread(target=time.sleep, args=(60,)).start(); time.sleep(60)"});
		std::string id;
		waitFor([&]() {
			id = threadIdOf(threaded);
			return !id.empty();
		}, 30);
		const std::string process = "a thread of pid " + threaded.pidText();
		const programAnswer killed = test.ft({"kill", id});
		test.check("kill passes over the id of a thread and names its process", killed.exit == 2 && threaded.isRunning()
			&& killed.says("pid " + id + " is no process but " + process), killed.all());
		const programAnswer listed = test.ft({"ps", "--pid", id});
		test.check("ps says so too", listed.exit == 2 && listed.says(process), listed.all());
		const programAnswer waited = test.ft({"wait", "--timeout", "0.2", "--pid", id});
		test.check("wait refuses the id of a thread, naming its process", waited.exit == 1 && waited.complains(process),
			waited.all());
	}

	void arguments(testCase& test) {
		const programAnswer signal = test.ft({"kill", "--signal", "BOGUS", "--pattern", "x"});
		test.check("kill names the signals it knows when given another", signal.exit == 1 && signal.complains("TERM"),
			signal.all());
		const programAnswer grace = test.ft({"kill", "--dry", "--grace", "60", std::to_string(::getpid())});
		test.check("kill lowers a grace over the most to it, saying so",
			grace.says("note: grace was lowered from 60 to 30, the most it takes"), grace.all());
		const programAnswer bare = test.ft({"kill"});
		test.check("kill needs a pattern or pids", bare.exit == 1 && bare.complains("pattern"), bare.all());
	}

	const testGroup GROUP("unit", {{"kill by a pattern", byPattern}, {"kill of a process that ignores TERM", ignoredTerm},
		{"kill spares its callers", sparedOnes}, {"kill of more than max", mostAtOnce}, {"kill by a pid", byPid},
		{"the id of a thread is no pid", threadIds}, {"kill arguments", arguments}});
}
