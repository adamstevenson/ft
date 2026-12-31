#include "exitStatus.h"

#include "toolMentions.h"

#include <csignal>
#include <map>

namespace {
	constexpr int SIGNAL_BASE = 128;

	struct signalWords {
		std::string name;
		// What a death by it most often means.
		std::string hint;
	};

	// Linux's signal numbers.
	const std::map<int, signalWords> SIGNALS = {
		{1, {"SIGHUP", ""}},
		{2, {"SIGINT", ""}},
		{3, {"SIGQUIT", ""}},
		{4, {"SIGILL", "an illegal instruction"}},
		{5, {"SIGTRAP", "a trap, often a failed check of its own"}},
		{6, {"SIGABRT", "an abort, often a failed assertion"}},
		{7, {"SIGBUS", "a bus error"}},
		{8, {"SIGFPE", "an arithmetic error"}},
		{9, {"SIGKILL", "often out of memory"}},
		{10, {"SIGUSR1", ""}},
		{11, {"SIGSEGV", "a segmentation fault"}},
		{12, {"SIGUSR2", ""}},
		{13, {"SIGPIPE", "its reader went away"}},
		{14, {"SIGALRM", ""}},
		{15, {"SIGTERM", ""}},
		{24, {"SIGXCPU", "its limit of processor time"}},
		{25, {"SIGXFSZ", "its limit on the size of a file"}},
		{31, {"SIGSYS", "a forbidden system call"}},
	};

	const std::map<int, std::string> CODES = {
		{exitStatus::TIMED_OUT, "timed out (the timeout(1) code)"},
		{exitStatus::NOT_STARTED, "found but could not be started"},
		{exitStatus::NOT_FOUND, "command not found"},
	};
}

std::string exitStatus::described(int exit) {
	const std::string words = meaning(exit);
	if(words.empty()) return "exit " + std::to_string(exit);
	return "exit " + std::to_string(exit) + ", " + words;
}

std::string exitStatus::meaning(int exit) {
	const auto code = CODES.find(exit);
	if(code != CODES.end()) return code->second;
	if(!SIGNALS.contains(exit - SIGNAL_BASE)) return "";
	return killedBy(exit - SIGNAL_BASE);
}

std::string exitStatus::killedBy(int signal) {
	const std::string words = "killed by " + signalName(signal);
	const auto known = SIGNALS.find(signal);
	if(known == SIGNALS.end() || known->second.hint.empty()) return words;
	std::string killer;
	if(signal == SIGKILL) killer = toolMentions::advice(" or ft_kill");
	return words + ", " + known->second.hint + killer;
}

std::string exitStatus::signalName(int signal) {
	const auto known = SIGNALS.find(signal);
	if(known == SIGNALS.end()) return "signal " + std::to_string(signal);
	return known->second.name;
}
