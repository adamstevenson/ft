#pragma once
#include "process.h"

#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <sys/types.h>

// A process that is held open while lines go to its stdin and come from its stdout. Each call that waits gives up when
// the process ends or this program is asked to end (interruption).
class spokenProcess {
public:
	// A copy of this process does the work and ends with the exit code it returns; the work may become another program.
	// Its stderr is added to the file. It is a process group of its own, so that a Ctrl-C reaches this program alone.
	spokenProcess(const std::function<int()>& work, const std::string& errorsPath);
	~spokenProcess();
	spokenProcess(const spokenProcess&) = delete;
	spokenProcess& operator=(const spokenProcess&) = delete;

	// Whether it could be started; the reason is in files::lastProblem().
	bool isStarted() const { return child > 0; }
	// False when not all of the text was taken.
	bool send(std::string_view text);
	// The next line of its output without the line end; nothing when there will be no more, or none came in time.
	std::optional<std::string> line(double mostSeconds = ANY_TIME);
	// Closes its stdin, which asks it to end, and kills it when it has not done so in time.
	process::ending end();

private:
	static constexpr double ANY_TIME = std::numeric_limits<double>::infinity();

	pid_t child = -1;
	int input = -1;
	int output = -1;
	std::string pending;
	std::optional<process::ending> ended;

	bool openPipes(int (&toChild)[2], int (&fromChild)[2]) const;
	// The latest is a time of the clock that steadySeconds() reads.
	bool awaitReady(int descriptor, short events, double latest = ANY_TIME) const;
	bool takeMore(double latest);
	void awaitEnd(double seconds) const;
};
