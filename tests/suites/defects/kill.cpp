// ft kill sends a signal no stronger than it was asked for, and says when it did.
#include "regex.h"
#include "startedProgram.h"
#include "testCase.h"

namespace {
	// One that needs so many seconds to end after a SIGTERM.
	startedProgram drainingFor(const std::string& seconds) {
		startedProgram shell({"/bin/sh", "-c",
			"trap 'sleep " + seconds + "; exit 0' TERM; echo ready; while :; do sleep 0.1; done"}, {.isSpokenTo = true});
		shell.line();
		return shell;
	}

	startedProgram ignoringTerm() {
		startedProgram sleeping({"/bin/sh", "-c", "trap '' TERM; echo ready; exec sleep 30"}, {.isSpokenTo = true});
		sleeping.line();
		return sleeping;
	}

	bool endedByTerm(const programAnswer& answer, const startedProgram& program, const std::string& wholeSeconds) {
		return regex::matches("~pid " + program.pidText() + " ended by TERM after " + wholeSeconds + "\\.\\ds~",
			answer.output) && !answer.says("KILL");
	}

	void slowExit(testCase& test) {
		const startedProgram slow = drainingFor("4");
		const programAnswer answer = test.ft({"kill", "--signal", "TERM", slow.pidText()});
		test.check("kill with a named signal and no grace waits for a slow exit and never sends KILL",
			answer.exit == 0 && endedByTerm(answer, slow, "[45]"), answer.all());
	}

	void namedSignalIgnored(testCase& test) {
		startedProgram stubborn = ignoringTerm();
		const programAnswer answer = test.ft({"kill", "--signal", "TERM", stubborn.pidText()});
		test.check("kill with a named signal leaves a process that ignores it running and says how to escalate",
			answer.exit == 1 && stubborn.isRunning() && answer.says("pid " + stubborn.pidText()
				+ " still running after 5s, not killed; grace=N escalates to KILL"), answer.all());
	}

	// A supervisor that sends TERM to a draining worker is to see it end by itself: grace=0 does not mean KILL at once.
	void noGrace(testCase& test) {
		startedProgram draining = drainingFor("3");
		const programAnswer answer = test.ft({"kill", "--signal", "TERM", "--grace", "0", draining.pidText()});
		const bool isRunningAfterCall = draining.isRunning();
		test.check("kill grace=0 sends TERM, does not wait, and says the draining process still runs",
			answer.exit == 0 && isRunningAfterCall && text::startsWith(answer.output,
				"signaled 1 process without waiting (grace=0, no KILL after it): 0 ended, 1 still running")
				&& answer.says("pid " + draining.pidText() + " sent TERM; still running (it may be handling the signal; ft_wait"
					" pid=" + draining.pidText() + " waits for it to end)"), answer.all());
		const process::ending drained = draining.ending();
		test.check("kill grace=0 never sends KILL: the draining process exits by itself with code 0",
			!draining.isRunning() && drained.signal == 0 && drained.exit == 0,
			"exit " + std::to_string(drained.exit) + ", signal " + std::to_string(drained.signal));
	}

	void noGraceNeeded(testCase& test) {
		startedProgram plain({"/bin/sh", "-c", "echo ready; exec sleep 30"}, {.isSpokenTo = true});
		plain.line();
		const programAnswer answer = test.ft({"kill", "--grace", "0", plain.pidText()});
		test.check("kill grace=0 says a process that exits on TERM ended", answer.exit == 0 && !plain.isRunning()
			&& text::startsWith(answer.output,
				"signaled 1 process without waiting (grace=0, no KILL after it): 1 ended, 0 still running")
			&& answer.says("pid " + plain.pidText() + " sent TERM; ended"), answer.all());
	}

	// The shell's kill never escalates, so a service that drains for 4 seconds is not to be killed after 3.
	void slowExitByDefault(testCase& test) {
		const startedProgram draining = drainingFor("4");
		const programAnswer answer = test.ft({"kill", draining.pidText()});
		test.check("kill with no signal and no grace lets a process that drains for 4 seconds end by TERM",
			answer.exit == 0 && endedByTerm(answer, draining, "[45]"), answer.all());
	}

	void ignoredByDefault(testCase& test) {
		startedProgram stubborn = ignoringTerm();
		const programAnswer answer = test.ft({"kill", stubborn.pidText()});
		test.check("kill with no signal and no grace leaves a process ignoring TERM running, and its first line gives the "
			"call that forces it", answer.exit == 1 && stubborn.isRunning() && text::startsWith(answer.output,
				"ended 0 processes; 1 still running, not killed; ft_kill pids=[" + stubborn.pidText() + "] grace=3 forces it\n")
				&& answer.says("pid " + stubborn.pidText() + " still running after 5s"), answer.all());
	}

	void escalation(testCase& test) {
		startedProgram stubborn = ignoringTerm();
		const programAnswer answer = test.ft({"kill", "--grace", "3", stubborn.pidText()});
		test.check("kill with a positive grace KILLs a process ignoring TERM and says so on the first line",
			answer.exit == 0 && !stubborn.isRunning() && !answer.says("no need to check")
				&& text::startsWith(answer.output, "ended 1 process, 1 of them by KILL after TERM was not enough in 3s\n"),
			answer.all());
	}

	void endedWithinGrace(testCase& test) {
		const startedProgram slow = drainingFor("0.5");
		const programAnswer answer = test.ft({"kill", "--grace", "3", slow.pidText()});
		test.check("kill with a positive grace lets a process end by TERM and needs no check", answer.exit == 0
			&& text::startsWith(answer.output, "ended 1 process; gone, no need to check")
			&& endedByTerm(answer, slow, "[012]"),
			answer.all());
	}

	const testGroup GROUP("defects", {{"kill waits for a slow exit", slowExit},
		{"kill leaves what ignores its signal", namedSignalIgnored}, {"kill without grace", noGrace},
		{"kill without grace of one that ends", noGraceNeeded}, {"plain kill waits for a slow exit", slowExitByDefault},
		{"plain kill leaves what ignores TERM", ignoredByDefault}, {"kill escalates", escalation},
		{"kill with grace that is enough", endedWithinGrace}});
}
