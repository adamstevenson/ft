// ft ps --tree and --mine: a process with what it started, and what this session started.
#include "regex.h"
#include "sessionFake.h"
#include "startedProgram.h"
#include "testCase.h"
#include "testEnvironment.h"

#include <unistd.h>

namespace {
	std::string sessionMarker() {
		return "ft-session-marker-" + std::to_string(::getpid());
	}

	void ofPid(testCase& test) {
		const std::string marker = "ft-tree-marker-" + std::to_string(::getpid());
		startedProgram parent({"/bin/sh", "-c", "exec 3<&0; /bin/sh -c 'read line' \"$0-leaf\" <&3 & echo $!; wait", marker},
			{.isSpokenTo = true});
		const std::string leaf = parent.line().value_or("none");
		const std::string leafStart("/bin/sh\0-c\0read line\0", 21);
		waitFor([&]() { return text::startsWith(test.read("/proc/" + leaf + "/cmdline"), leafStart); });
		const programAnswer run = test.ft({"ps", "--tree", "--pid", parent.pidText()});
		test.check("ps --tree prints the root, then each child indented under it with its age and command", run.exit == 0
			&& regex::matches("~^" + parent.pidText() + "\\s+\\d+s\\s+\\S+ -c .*" + marker + "$~m", run.output)
			&& regex::matches("~^  " + leaf + "\\s+\\d+s\\s+\\S+ -c read line " + marker + "-leaf$~m", run.output), run.all());
		test.check("ps --tree opens with a sentence counting the processes",
			text::startsWith(run.output, "2 processes in the tree of pid " + parent.pidText()), run.output);
		const programAnswer unmatched = test.ft({"ps", "--tree", "--pid", parent.pidText(), "--pattern",
			"no-such-process-" + std::to_string(::getpid())});
		test.check("ps --tree with a pattern no process matches exits 2", unmatched.exit == 2, unmatched.all());
		const programAnswer gone = test.ft({"ps", "--tree", "--pid", "4194000"});
		test.check("ps --tree of a pid that is not running exits 2 with a sentence", gone.exit == 2
			&& gone.says("no process with pid 4194000"), gone.all());
	}

	void ofSession(testCase& test) {
		const std::string marker = sessionMarker();
		const fakeSession session = fakeSession::running(test, marker, {"ps", "--tree"});
		test.check("ps --tree defaults to the session's top process and leaves out its own call", session.exit == 0
			&& text::contains(session.output, "pid " + session.root + " is this session's top process")
			&& regex::matches("~^  " + session.child + "\\s~m", session.output)
			&& !text::contains(session.output, marker + "-orphan"), session.report);
	}

	void mine(testCase& test) {
		const std::string marker = sessionMarker();
		const fakeSession session = fakeSession::running(test, marker, {"ps", "--mine", "--clip", "2000"});
		test.check("ps --mine lists what the session started that still runs", session.exit == 0
			&& regex::matches("~^\\s*" + session.child + "\\s+" + session.root + "\\s~m", session.output), session.report);
		test.check("ps --mine flags an orphan tied to the session's folder",
			regex::matches("~^! pid " + session.orphan + " was orphaned .*" + marker + "-orphan~m", session.output),
			session.report);
		test.check("ps --mine leaves out an orphan that names a folder whose path only holds the session's",
			session.strangers.size() == 2
			&& !regex::matches("~pid (" + text::join("|", session.strangers) + ") was orphaned~", session.output),
			session.report);
		test.check("ps --mine leaves out ft's own call chain", session.exit == 0
			&& !regex::matches("~\\sfakeSession\\.sh|\\bft ps --mine~", session.output), session.output);
	}

	const testGroup GROUP("unit", {{"ps tree of a pid", ofPid}, {"ps tree of the session", ofSession}, {"ps mine", mine}});
}
