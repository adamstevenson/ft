#include "confinedCheck.h"

#include "fail.h"
#include "files.h"
#include "process.h"
#include "sandbox.h"

#include <chrono>
#include <csignal>
#include <thread>

namespace {
	// The sandbox kills what does not end within five seconds of being asked.
	constexpr std::chrono::seconds LONGEST_END{8};
	constexpr std::chrono::milliseconds BETWEEN_LOOKS{20};
	// What a shell returns for a program it cannot start.
	constexpr int NOT_STARTED = 127;

	int becomeConfined(const std::string& folder, const Strings& confined, const std::string& temporaryFolder) {
		sandbox::confine({.folder = folder}, temporaryFolder);
		process::become(process::find(confined[0]), Strings(confined.begin() + 1, confined.end()));
		console::err("cannot start " + confined[0] + " in the sandbox: " + files::lastProblem() + "\n");
		return NOT_STARTED;
	}
}

std::string confinedCheck::obstacle(const std::string& folder) {
	const std::string missing = sandbox::missing();
	if(!missing.empty()) return missing;
	if(!sandbox::holdsHome(folder)) return "";
	return folder + " holds your home folder, and the sandbox is for one project below it";
}

Strings confinedCheck::command(const std::string& folder, const Strings& confined) {
	Strings words = {process::ownPath(), ACTION, folder};
	words.insert(words.end(), confined.begin(), confined.end());
	return words;
}

void confinedCheck::askToEnd(pid_t started) {
	if(::kill(started, SIGTERM) != 0) return;
	const auto latest = std::chrono::steady_clock::now() + LONGEST_END;
	while(!process::hasEnded(started) && std::chrono::steady_clock::now() < latest) {
		std::this_thread::sleep_for(BETWEEN_LOOKS);
	}
}

int confinedCheck::run(const Strings& arguments) {
	if(arguments.size() < 3) fail("leanft: confined takes a folder and a command", FT_NO_MATCH);
	const std::string& folder = arguments[1];
	const Strings confined(arguments.begin() + 2, arguments.end());
	return sandbox::supervise([&](const std::string& temporaryFolder) {
		return becomeConfined(folder, confined, temporaryFolder);
	});
}
