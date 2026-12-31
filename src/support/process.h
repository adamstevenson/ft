#pragma once
#include "text.h"

#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <sys/types.h>

// Running other programs, and this program's own console. Several threads may use run(), runCopy() and start() at once.
namespace process {
	// What main does first, with what the program was started as. An ignored signal, or a closed stdin, stdout or
	// stderr, that it inherits then changes nothing for the programs it runs.
	void begin(const std::string& startedAs);

	struct call {
		// The program and its arguments, found on PATH, never read by a shell.
		Strings command;
		// Given on its stdin; without it stdin is empty.
		std::optional<std::string> input = std::nullopt;
		// '' for the current folder.
		std::string folder = "";
		// "NAME=value" each, in place of this program's environment.
		std::optional<Strings> environment = std::nullopt;
		// stderr goes into output, in the order it was written.
		bool mergesErrors = false;
		// Seconds after which it is killed; 0 for never.
		double timeout = 0;
		// Stops what it started once its time is up, before the program itself gets a SIGKILL.
		std::function<void(pid_t)> stop = nullptr;
		// An open file read as its stdin in place of the input; -1 for none.
		int inputFile = -1;
		// It and what it starts are a process group of their own, and all of the group is stopped with it.
		// That group is in a session of its own, without a terminal: one that asks there fails at once and does not wait.
		bool leadsGroup = false;
		// Take what it writes as it comes, in place of the result's output and errors.
		std::function<void(std::string_view)> takeOutput = nullptr;
		std::function<void(std::string_view)> takeErrors = nullptr;
	};

	struct result {
		// False when the program could not be started, the reason in files::lastProblem().
		bool started = false;
		pid_t pid = -1;
		// What it returned, or 128 plus the signal that ended it; -1 when the system does not say.
		int exit = -1;
		int signal = 0;
		bool timedOut = false;
		// Its time was up, but it could not be stopped, as one of another user (sudo) cannot. It was left running, so there
		// is no exit code.
		bool stillRuns = false;
		std::string output;
		std::string errors;
	};

	// Runs a program until it ends or its time is up. What it leaves running does not hold the call, even with its
	// output still open. On Linux the program ends with this process, and with the thread that called this, which waits
	// here for it anyway.
	result run(const call& call);
	// The work done in a copy of this process, which reads the input on its stdin and ends with the exit code the
	// work returns. The result is that of a program, and it ends as one.
	result runCopy(const std::function<int()>& work, const std::string& input);

	// Told of each child of run() and runCopy(), on the thread that called them. Either may be left out.
	struct childWatcher {
		// Right after it was started.
		std::function<void(pid_t)> started;
		// Once it has ended and before its exit code is asked for, so its pid is no other process's yet. Of one that still
		// ran when run() returned this is told by a later run() of the thread, and never once the thread names another
		// watcher.
		std::function<void(pid_t)> ended;
	};
	// Holds for what the calling thread runs, until it names another; nullptr for none. The watcher must outlive that.
	void watchChildren(const childWatcher* watcher);

	// Held while a copy of this process is made, and by whoever changes or reads what the threads share and a copy uses
	// too: the list of temporary files, the output buffer, the environment and its time zone, the statics inside
	// functions while they are set up, and what PCRE, OpenSSL and iconv guard with mutexes of their own. No other mutex
	// guards these alone, or a copy could be made while a thread it does not have holds that one. So nobody who holds it waits
	// for another thread, and no handler of a signal takes it.
	std::recursive_mutex& sharedState();

	// Whether the name is a program on PATH, or an executable file when it holds a slash; its path, or ''. An entry of
	// PATH that is relative, or empty and so the current folder, is taken from the folder, as is a name with a slash; ''
	// is the current one. The path is absolute, but for a name with a slash and no folder, which stays as it is.
	std::string find(const std::string& name, const std::string& folder = "");

	// What a started process speaks through: descriptors for its stdin, stdout and stderr.
	struct streams {
		int input;
		int output;
		int errors;
	};

	struct ending {
		// What it returned, or 128 plus the signal that ended it; -1 when the system does not say.
		int exit = -1;
		int signal = 0;
	};

	// Starts a copy of this process that does the work and ends with the exit code it returns, or with that of the error
	// that stopped it, which goes to its stderr. Its pid, below 0 when none can be started. No signal is blocked in it,
	// whatever the calling thread blocks.
	pid_t start(const streams& streams, const std::function<int()>& work);
	// Called in such a copy: on Linux it ends when the process that started it does, however that ends. The system sees
	// to that by the thread that started it: such a thread has to live until its child was waited for, or the child is
	// killed with it.
	void endWithParent(pid_t parent);
	// Whether a started process has ended. Its exit code stays there for endOf().
	bool hasEnded(pid_t child);
	// Waits until a started process ends.
	ending endOf(pid_t child);
	// What a status from waitpid() says.
	ending endingOf(int status);

	// From here on, a signal that ends this process, or the reader of its stdout going away, first stops every program
	// and copy that a thread of it waits for, and all they started. A copy is asked to end, so it can remove its
	// temporary files, and killed when it does not. What start() started is left alone. A thread whose child was stopped
	// so does not go on. signalTree sends its signal to the process and a SIGKILL to every process under it; several
	// threads may call it at once.
	void endWithReader(const std::function<void(pid_t root, int signal)>& signalTree);

	// Keeps an open file or socket from the programs this one becomes or starts.
	void keepToSelf(int descriptor);
	// Opens a pipe, its reading end first, that is kept so from the start: no program that another thread starts
	// meanwhile gets it. False when it cannot be opened, the reason in errno.
	bool openPipe(int (&ends)[2]);

	std::string environmentValue(const std::string& name);

	// Where this program's own file is, once begin() or this has been given what it was started as.
	void rememberOwnPath(const std::string& startedAs);
	const std::string& ownPath();
	// Replaces this program with another, which keeps its stdin, stdout and pid; its temporary files are removed first.
	// A script without a #! line is run by sh. The path has to hold a slash, as nothing is looked for on PATH. Returns
	// only when that fails, the reason in errno and files::lastProblem().
	void become(const std::string& path, const Strings& arguments);
}

namespace console {
	// Written when the buffer fills, before anything goes to stderr or another program starts, and at the end.
	void out(std::string_view text);
	void err(std::string_view text);
	void flush();
	// What main ends with: the exit code, or that of an error when the output could not all be written, as on a full
	// disk. That is then said on stderr after the program's name.
	int finish(const std::string& program, int exitCode);
	// Written at once and without the buffer, so a thread may call it while another uses out().
	void outNow(std::string_view text);
	// All of stdin; one that cannot be read is an error.
	std::string input();
}
