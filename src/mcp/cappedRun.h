#pragma once
#include "ftResult.h"
#include "json.h"
#include "procTable.h"
#include "text.h"

#include <functional>
#include <string>
#include <sys/types.h>

// Running a program for ft_run, ft_exec, ft_git and ft_rs: no shell, its shown output capped, its result an ftResult.
class cappedRun {
public:
	static constexpr long long DEFAULT_TIMEOUT = 300;
	// The most a reply shows of what a program wrote.
	static constexpr std::size_t OUTPUT_LIMIT = 20000;
	// The most of its stdout that is kept for a filter or a next step, so that a program that never stops writing cannot
	// take all memory.
	static constexpr std::size_t KEPT_LIMIT = 16 * 1024 * 1024;
	// The most of its stderr that is kept for a filter, from its end.
	static constexpr std::size_t ERRORS_KEPT = 2 * 1024 * 1024;

	struct program {
		// The tool that runs it, as its errors name it.
		std::string tool;
		// The first word is a path.
		Strings command;
		std::string folder;
		// The seconds after which it and all it started are killed.
		long long timeout = DEFAULT_TIMEOUT;
		std::string input = "";
		// "NAME=value" each. It gets these, PATH and HOME, and nothing else of this process's environment.
		Strings environment = {};
		// Stops it and all it started once the time is up. What still runs after that gets a SIGKILL.
		std::function<void(pid_t)> stop = procTable::stopTree;
	};

	struct capture {
		int exit = 0;
		// The signal that ended it, 0 for none.
		int signal = 0;
		bool timedOut = false;
		// Its pid when it could not be stopped then and still runs, without an exit code; 0 for any other.
		pid_t leftRunning = 0;
		double seconds = 0;
		// The folder it ran in.
		std::string folder;
		// Its stdout up to KEPT_LIMIT and the last ERRORS_KEPT bytes of its stderr, where a program says what went wrong;
		// and how many bytes of each were lost.
		std::string output;
		long long outputLost = 0;
		std::string errors;
		long long errorsLost = 0;
		// Whether the program was given no input and tried to read some.
		bool missedInput = false;
	};

	static capture of(const program& program);
	// The program's path; an error when it is not on PATH.
	static std::string onPath(const std::string& tool, const std::string& name);
	// The timeout asked for in whole seconds, at least 1 and at most three years. A stdio client waits as long as a call
	// takes, so the timeout asked for is the one that runs.
	static long long timeoutIn(const Json& arguments);

	// The status line above a program's output: it names a death by signal or a conventional code, or that the time ran
	// out.
	static std::string statusLine(const capture& capture, long long timeout);
	// "KILLED after 60 seconds", and of one left running ", but pid 4312 could not be stopped and still runs" after that.
	static std::string killedAfter(long long timeout, pid_t leftRunning = 0);
	// " (1.25s, timeout 60s)", which ends a status line.
	static std::string timing(const capture& capture, long long timeout);
	// The status line is the verdict, the start of the output the body, all of stdout alone the data (as | hands on
	// stdout only), and what was cut a note. When both streams wrote, the body shows stdout and then stderr under a
	// "stderr (N lines):" label, so a warning is never read as output. A program left running is told of in a note when the
	// status line does not say it.
	static ftResult result(const std::string& status, const capture& capture);
	// The same result with all the program wrote as its body, for a reader that takes only a part of it; any other
	// result as it is.
	static ftResult uncut(ftResult result);
	// The same with all that was kept of its stderr in the body too, for a filter.
	static ftResult whole(ftResult result);
	// Whether a note tells of output that a reader of this result did not get: cut from what is shown, or lost.
	static bool isLossNote(const std::string& note);
	// "only the first 16MB of stdout were kept, and the 512 bytes after them are lost"
	static std::string lostWords(long long lostBytes);
	// "only the last 2MB of stderr were kept, and the 512 bytes before them are lost"
	static std::string lostErrorsWords(long long lostBytes);
	// "stderr (3 lines):" and the lines a program wrote there.
	static std::string errorsSection(const std::string& errors);
};
