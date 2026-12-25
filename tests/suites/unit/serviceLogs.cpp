// ft service still tells of the daemon when its log cannot be shown, and says why it cannot.
#include "testCase.h"

#include <unistd.h>

namespace {
	void writePidfile(testCase& test) {
		test.write("own.pid", std::to_string(::getpid()));
	}

	programAnswer withLog(const testCase& test, const std::string& log) {
		return test.ft({"service", "--pidfile", "own.pid", "--log", log});
	}

	void closedLog(testCase& test) {
		if(::getuid() == 0) return;
		writePidfile(test);
		test.write("closed.log", "a line\n", 0200);
		const programAnswer running = withLog(test, "closed.log");
		test.check("a log this user may not read is a note beside a running daemon", running.exit == 0
			&& text::startsWith(running.output, "running: pid ")
			&& running.says("note: log closed.log cannot be read: Permission denied"), running.all());
		test.write("own.pid", "4194000\n");
		const programAnswer stopped = withLog(test, "closed.log");
		test.check("and leaves the exit code of one that does not run", stopped.exit == 2
			&& text::startsWith(stopped.output, "not running: "), stopped.all());
	}

	void noLog(testCase& test) {
		writePidfile(test);
		test.makeFolder("logs");
		test.answers("a folder is named as one", withLog(test, "logs"), 0, "note: log logs is a folder");
		test.answers("a missing log does not exist", withLog(test, "none.log"), 0, "note: log none.log does not exist");
	}

	void logInClosedFolder(testCase& test) {
		if(::getuid() == 0) return;
		writePidfile(test);
		test.makeFolder("closed", 0);
		test.answers("a closed folder hides its log, which may exist", withLog(test, "closed/a.log"), 0,
			"note: log closed/a.log cannot be read: Permission denied");
	}

	const testGroup GROUP("unit", {{"service and a closed log", closedLog}, {"service and no log", noLog},
		{"service and a log in a closed folder", logInClosedFolder}});
}
