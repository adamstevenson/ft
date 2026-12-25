#include "programRun.h"

#include "fail.h"
#include "files.h"
#include "process.h"
#include "procTable.h"
#include "wallClock.h"

#include <algorithm>
#include <unistd.h>

extern char** environ;

namespace {
	process::result run(process::call call) {
		// A stopped test runner's workers (node, a php child) would run on, so the whole tree goes.
		call.stop = procTable::stopTree;
		process::result result = process::run(call);
		if(!result.started) fail("could not start " + call.command[0] + ": " + files::lastProblem());
		return result;
	}

	// This program's environment with these settings in place of its own of the same names.
	Strings environmentWith(Strings settings) {
		const std::size_t given = settings.size();
		for(char** entry = environ; *entry != nullptr; entry++) {
			const std::string inherited = *entry;
			const std::string name = inherited.substr(0, inherited.find('=') + 1);
			const bool isReplaced = std::any_of(settings.begin(), settings.begin() + static_cast<std::ptrdiff_t>(given),
				[&](const std::string& setting) { return text::startsWith(setting, name); });
			if(!isReplaced) settings.push_back(inherited);
		}
		return settings;
	}
}

programRun::captured programRun::capture(const Strings& command, const std::string& folder, double seconds) {
	const process::result result = run({.command = command, .folder = folder, .timeout = seconds});
	return {result.exit, result.output, result.errors, result.timedOut};
}

programRun::watchedRun programRun::watched(const Strings& command, const std::string& folder, double timeout,
		const Strings& environment) {
	const double started = wallClock::preciseNow();
	const process::result result = run({.command = command, .folder = folder,
		.environment = environmentWith(environment), .mergesErrors = true, .timeout = timeout});
	return {result.exit, result.output, wallClock::preciseNow() - started, result.timedOut, timeout};
}
