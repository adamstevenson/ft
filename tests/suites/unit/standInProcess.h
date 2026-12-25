#pragma once
#include "files.h"
#include "startedProgram.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <functional>
#include <string>
#include <unistd.h>

// Processes for ft to find, wait for and stop.
namespace standInProcess {
	// Runs without a child until it is stopped. Its command line ends with "-c read line words...".
	inline startedProgram waiting(const Strings& words) {
		Strings command = {"/bin/sh", "-c", "read line"};
		command.insert(command.end(), words.begin(), words.end());
		startedProgram started(command, {.isSpokenTo = true});
		const std::string shown = "/proc/" + started.pidText() + "/cmdline";
		waitFor([&shown]() { return text::contains(files::read(shown).value_or(""), "read line"); });
		return started;
	}

	// Whether the process has started an ft that waits by now.
	inline bool hasFtWaiting(pid_t caller) {
		const std::string mainThread = "/proc/" + std::to_string(caller) + "/task/" + std::to_string(caller);
		for(const std::string& child : text::split(" ", files::read(mainThread + "/children").value_or(""))) {
			if(child.empty()) continue;
			if(text::contains(files::read("/proc/" + child + "/stat").value_or(""), "(ft) S ")) return true;
		}
		return false;
	}

	// Does the work so many seconds after a call of ft has come to wait for it, and ends. A busy machine can take longer
	// than that to start ft.
	inline startedProgram later(double seconds, const std::function<void()>& work) {
		return startedProgram([seconds, &work]() {
			const pid_t test = ::getppid();
			waitFor([test]() { return hasFtWaiting(test); }, 30);
			wallClock::sleep(seconds);
			work();
			return 0;
		});
	}
}
