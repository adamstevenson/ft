// ft wait: each condition met and not met in time, and what it refuses.
#include "answerWords.h"
#include "fakeServers.h"
#include "files.h"
#include "regex.h"
#include "standInProcess.h"
#include "testCase.h"
#include "waitCondition.h"

#include <cmath>
#include <csignal>
#include <sys/socket.h>
#include <unistd.h>

namespace {
	using namespace answerWords;
	using standInProcess::later;

	const std::string GROWN = "first\nsecond\nnoise\nready on 9001\n";

	void filesAppearing(testCase& test) {
		const programAnswer atOnce = test.ft({"wait", "--file", "."});
		test.check("wait meets a condition that already holds at once", atOnce.exit == 0
			&& text::startsWith(atOnce.output, "met after 0.0s: "), atOnce.all());
		const startedProgram writer = later(0.3, []() { files::write("late.txt", "hello"); });
		const programAnswer appeared = test.ft({"wait", "--file", "late.txt"});
		test.check("wait --file is met when the file appears", appeared.exit == 0
			&& regex::matches(R"(~^met after (0\.[2-9]|[1-9]\d*\.\d)s: .*late\.txt appeared \(5 bytes\)~)",
				appeared.output), appeared.all());
		const programAnswer never = test.ft({"wait", "--timeout", "0.3", "--file", "never.txt"});
		test.check("wait times out with exit 2 and the current state", never.exit == 2
			&& text::startsWith(never.output, "timed out after 0.3s: ") && never.says("never.txt still does not exist"),
			never.all());
		const startedProgram remover = later(0.3, []() { files::removeFile("late.txt"); });
		const programAnswer gone = test.ft({"wait", "--gone", "late.txt"});
		test.check("wait --gone is met when the path disappears", gone.exit == 0 && gone.says("late.txt is gone"),
			gone.all());
	}

	void growingFile(testCase& test) {
		test.write("grow.log", "first\n");
		const startedProgram firstWriter = later(0.3, []() { files::append("grow.log", "second\n"); });
		const programAnswer changed = test.ft({"wait", "--change", "grow.log"});
		test.check("wait --change is met when the file changes and gives the new size", changed.exit == 0
			&& changed.says("size 6 bytes → 13 bytes"), changed.all());
		const startedProgram secondWriter = later(0.3, []() { files::append("grow.log", "noise\nready on 9001\n"); });
		const programAnswer matched = test.ft({"wait", "--line", "ready on \\d+", "--in", "grow.log"});
		test.check("wait --line is met by a matching line appended after the call starts, and quotes it", matched.exit == 0
			&& hasAll(matched.output, {"line 4 of ", "ready on 9001"}), matched.all());
	}

	void linesAlreadyThere(testCase& test) {
		test.write("grow.log", GROWN);
		const programAnswer ignored = test.ft({"wait", "--timeout", "0.3", "--line", "ready", "--in", "grow.log"});
		test.check("wait --line ignores the lines already there", ignored.exit == 2 && ignored.says("no new line matched"),
			ignored.all());
		const programAnswer fromStart = test.ft({"wait", "--from-start", "--line", "ready", "--in", "grow.log"});
		test.check("wait --line --from-start also searches what is there", fromStart.exit == 0
			&& fromStart.says("line 4 of "), fromStart.all());
		const programAnswer inFile = test.ft({"wait", "--line", "ready", "--file", "grow.log"});
		test.check("wait --line with --file looks for the line anywhere in that file", inFile.exit == 0
			&& inFile.says("line 4 of "), inFile.all());
		const programAnswer twoConditions = test.ft({"wait", "--line", "ready", "--file", "grow.log", "--port", "1"});
		test.check("wait --line with --file refuses a further condition", twoConditions.exit == 1
			&& twoConditions.complains("one condition"), twoConditions.all());
		const programAnswer stray = test.ft({"wait", "--line", "ready", "--file", "grow.log", "--status", "200"});
		test.check("and a flag of another condition", stray.exit == 1 && stray.complains("--status belongs with --http"),
			stray.all());
		const programAnswer unmatched = test.ft({"wait", "--timeout", "0.3", "--line", "finished", "--file", "grow.log"});
		test.check("and is not met by the file alone", unmatched.exit == 2 && unmatched.says("no line matched 'finished'"),
			unmatched.all());
	}

	// The file is written, and changed 0.6 seconds later within the same second: its time in seconds stays the same.
	int changeWithinSecond() {
		while(std::fmod(wallClock::preciseNow(), 1) > 0.05) wallClock::sleep(0.005);
		const std::string content = text::repeat("a", 2000000);
		files::write("big", content);
		files::makeFolder("folder");
		files::write("started", "");
		wallClock::sleep(0.6);
		if(standInProcess::hasFtWaiting(::getppid())) files::write("seen", "");
		files::write("folder/new", "");
		files::write("big", text::upper(content));
		return 0;
	}

	// On a busy machine ft may see the file only after its change, which says nothing of ft, so it is tried again.
	void checkQuickChange(testCase& test, const std::string& name, const std::string& words) {
		constexpr int MOST_TRIALS = 10;
		programAnswer answer;
		for(int trial = 0; trial < MOST_TRIALS && !files::exists("seen"); trial++) {
			for(const std::string left : {"started", "folder/new"}) files::removeFile(left);
			const startedProgram writer(changeWithinSecond);
			waitFor([]() { return files::exists("started"); }, 10);
			answer = test.ft({"wait", "--timeout", "5", "--interval", "0.8", "--change", name});
		}
		test.check("wait --change sees a change to a " + name + " within the second of the one before", answer.exit == 0
			&& answer.says(words), answer.all());
	}

	void quickFolderChange(testCase& test) {
		checkQuickChange(test, "folder", "an entry was added");
	}

	void quickFileChange(testCase& test) {
		checkQuickChange(test, "big", "written again at the same size");
	}

	const std::string STARTED_OVER = "ready on 9001\nand more lines\n";

	// A log started over during the wait, at least as long as it was.
	void checkRestart(testCase& test, const std::string& how, const std::string& before,
		const std::function<void()>& restart) {
		test.write("restarted.log", before);
		const startedProgram writer = later(0.3, restart);
		const programAnswer answer = test.ft({"wait", "--timeout", "10", "--line", "ready on", "--in", "restarted.log"});
		test.check("wait --line reads a log " + how + " from its first line", answer.exit == 0 && answer.says("line 1 of "),
			answer.all());
	}

	void replacedLog(testCase& test) {
		checkRestart(test, "replaced by a longer file", "an older start\n", []() {
			files::write("restarted.log.new", STARTED_OVER + STARTED_OVER);
			files::rename("restarted.log.new", "restarted.log");
		});
	}

	void overwrittenLog(testCase& test) {
		checkRestart(test, "written over by longer text", "an older start\n",
			[]() { files::write("restarted.log", STARTED_OVER + STARTED_OVER); });
		const std::string sameSize = text::repeat("x", static_cast<long long>(STARTED_OVER.size()) - 1) + "\n";
		checkRestart(test, "written over at the same size", sameSize, []() { files::write("restarted.log", STARTED_OVER); });
	}

	// The port is bound from the start and listened on later, so that no other process can take it meanwhile.
	void ports(testCase& test) {
		loopbackSocket reserved({.listens = false});
		const std::string port = reserved.portText();
		const programAnswer closed = test.ft({"wait", "--timeout", "0.3", "--port", port});
		test.check("wait --port times out saying the port is still closed", closed.exit == 2
			&& closed.says("port " + port + " still closed; nothing listening"), closed.all());

		const startedProgram listener([&reserved]() {
			wallClock::sleep(0.3);
			::listen(reserved.descriptor(), 1);
			wallClock::sleep(60);
			return 0;
		});
		reserved.close();
		const programAnswer open = test.ft({"wait", "--port", port});
		test.check("wait --port is met when the port listens and names the process", open.exit == 0
			&& open.says("port " + port + ": listening on 127.0.0.1 (tcp), pid " + listener.pidText()), open.all());
		const startedProgram stopper = later(0.3, [&listener]() { listener.signal(SIGTERM); });
		const programAnswer freed = test.ft({"wait", "--port-free", port});
		test.check("wait --port-free is met when the listener goes", freed.exit == 0
			&& freed.says("port " + port + ": nothing listening"), freed.all());
	}

	void processes(testCase& test) {
		const std::string marker = "ft-wait-marker-" + std::to_string(::getpid());
		startedProgram brief = standInProcess::waiting({marker});
		const std::string pid = brief.pidText();
		const programAnswer running = test.ft({"wait", "--process", marker});
		test.check("wait --process names the running match", running.exit == 0 && running.says("pid " + pid), running.all());
		const startedProgram stopper = later(0.3, [&brief]() { brief.signal(SIGTERM); });
		const programAnswer exited = test.ft({"wait", "--pid", pid});
		test.check("wait --pid is met when the process exits", exited.exit == 0 && exited.says("pid " + pid + " exited"),
			exited.all());
		const programAnswer gone = test.ft({"wait", "--process-gone", marker});
		test.check("wait --process-gone is met when nothing matches", gone.exit == 0 && gone.says("no process matches"),
			gone.all());
		const programAnswer itself = test.ft({"wait", "--timeout", "0.3", "--process", marker});
		test.check("wait --process never matches its own command line", itself.exit == 2
			&& text::startsWith(itself.output, "timed out after 0.3s: no process matches"), itself.all());
	}

	void conditionsGiven(testCase& test) {
		test.write("grow.log", GROWN);
		const programAnswer none = test.ft({"wait"});
		test.check("wait needs a condition", none.exit == 1 && none.complains("one condition"), none.all());
		const programAnswer two = test.ft({"wait", "--file", ".", "--gone", "."});
		test.check("wait refuses two conditions, naming them", two.exit == 1
			&& two.complains("one condition, not --file and --gone together"), two.all());
		const programAnswer onePath = test.ft({"wait", "--timeout", "0.2", "--file", "grow.log", "--change", "grow.log"});
		test.check("wait with file and change naming one path waits for its change", onePath.exit == 2
			&& text::startsWith(onePath.output, "timed out after 0.2s"), onePath.all());
		const programAnswer noFile = test.ft({"wait", "--line", "x"});
		test.check("wait --line needs --in", noFile.exit == 1 && noFile.complains("--in"), noFile.all());
		const programAnswer sameFile = test.ft({"wait", "--timeout", "0.2", "--from-start", "--line", "ready",
			"--in", "grow.log", "--file", "grow.log"});
		test.check("wait takes file beside line and in when both name one path", sameFile.exit == 0
			&& text::startsWith(sameFile.output, "met after"), sameFile.all());
		const programAnswer otherFile = test.ft({"wait", "--line", "ready", "--in", "grow.log", "--file", "."});
		test.check("and refuses them when they name two", otherFile.exit == 1 && otherFile.complains("one condition"),
			otherFile.all());
	}

	void timeouts(testCase& test) {
		const programAnswer lowered = test.ft({"wait", "--timeout", "601", "--file", "."});
		test.check("wait lowers a timeout over 600s to it, saying so", lowered.exit == 0
			&& lowered.says("note: timeout was lowered from 601 to 600, the most it takes"), lowered.all());
		const programAnswer negative = test.ft({"wait", "--timeout", "-1", "--file", "."});
		test.check("wait refuses a timeout below 0", negative.exit == 1
			&& negative.complains("--timeout takes 0 to 600 seconds, not -1"), negative.all());
	}

	// The text is made after the last look, so the port may be free by then.
	void portFreedTooLate(testCase& test) {
		const loopbackSocket silent({.listens = false});
		test.same("wait --port-free says when the port was freed only after the last look",
			waitCondition::portFrees(silent.port())->pendingText(),
			"port " + silent.portText() + " was freed only after the last look");
	}

	const testGroup GROUP("unit", {{"wait for a file", filesAppearing}, {"wait for a file to grow", growingFile},
		{"wait for a line that is there", linesAlreadyThere}, {"wait for a quick change of a folder", quickFolderChange},
		{"wait for a quick change of a file", quickFileChange}, {"wait on a log that is replaced", replacedLog},
		{"wait on a log that is written over", overwrittenLog}, {"wait for a port", ports}, {"wait for a process", processes},
		{"wait for a port freed too late", portFreedTooLate}, {"wait conditions", conditionsGiven},
		{"wait timeouts", timeouts}});
}
