#pragma once
#include <string>

// What an exit code says beyond its number. In the shell's convention a program killed by a signal exits with
// 128 + the signal's number, and timeout(1) and the shell keep 124, 126 and 127 for themselves; ft_run, ft_exec,
// ft_git and ft_job name these, so a reader need not decode 137 by hand.
class exitStatus {
public:
	static constexpr int TIMED_OUT = 124;
	// It may not be executed, or its folder may not be entered.
	static constexpr int NOT_STARTED = 126;
	static constexpr int NOT_FOUND = 127;

	// "exit 137, killed by SIGKILL, often out of memory or ft_kill", or "exit 3" for a plain code.
	static std::string described(int exit);
	// The words an exit code carries, or '' for an ordinary code.
	static std::string meaning(int exit);
	// "killed by SIGSEGV, a segmentation fault"; a signal not known here goes by its number.
	static std::string killedBy(int signal);
	// "SIGTERM", or "signal 40".
	static std::string signalName(int signal);
};
