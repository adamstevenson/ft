// A process whose main thread has ended shows the state of a zombie, but runs on in its other threads.
#include "files.h"
#include "startedProgram.h"
#include "testCase.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <sys/syscall.h>
#include <thread>
#include <unistd.h>

namespace {
	startedProgram withoutMainThread() {
		startedProgram program([]() {
			std::thread([]() { wallClock::sleep(60); }).detach();
			return static_cast<int>(::syscall(SYS_exit, 0));
		});
		const std::string stat = "/proc/" + program.pidText() + "/stat";
		waitFor([&stat]() { return text::contains(files::read(stat).value_or(""), ") Z "); });
		return program;
	}

	void stillRunning(testCase& test) {
		const startedProgram program = withoutMainThread();
		test.answers("wait does not take it for exited",
			test.ft({"wait", "--pid", program.pidText(), "--timeout", "0"}), 2, "timed out");
		const programAnswer tree = test.ft({"ps", "--tree", "--pid", program.pidText()});
		test.check("nor does ps --tree", tree.exit == 0 && !tree.says("exited"), tree.all());
		test.write("odd.pid", program.pidText());
		test.answers("nor does service, whose pidfile names it",
			test.ft({"service", "--pidfile", "odd.pid"}), 0, "running: pid " + program.pidText());
	}

	void killed(testCase& test) {
		startedProgram program = withoutMainThread();
		const programAnswer answer = test.ft({"kill", program.pidText()});
		test.check("kill signals it and says that TERM ended it", answer.exit == 0
			&& answer.says("pid " + program.pidText() + " ended by TERM") && !program.isRunning(), answer.all());
	}

	const testGroup GROUP("unit", {{"process without its main thread", stillRunning},
		{"kill of a process without its main thread", killed}});
}
