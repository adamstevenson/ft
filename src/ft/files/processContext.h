#pragma once
#include <string>

// How long a process has run and in which folder, for a row about it: "up 2h05m in /srv/app".
class processContext {
public:
	// started is the epoch second the process started at.
	static std::string of(long long pid, long long started);
};
