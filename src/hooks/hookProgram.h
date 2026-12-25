#pragma once
#include "hook.h"

#include <functional>
#include <string>

namespace hookProgram {
	// Hands the hook the JSON on stdin; the exit code. That is always 0, and input that cannot be read is no call at all:
	// a broken hook must never stop a session. What went wrong is on stderr.
	int run(const hook& hook);
	// Any other call of such a program: the exit code of the work, or of the error that stopped it, which goes to stderr.
	int finish(const std::function<int()>& work);
	// The command line that has this program run a hook; the words are what its arguments are, quoted as they need it.
	std::string command(const std::string& words);
}
