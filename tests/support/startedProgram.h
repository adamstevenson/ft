#pragma once
#include "process.h"
#include "text.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

struct startOptions {
	// '' for the current one.
	std::string folder = "";
	std::optional<Strings> environment = std::nullopt;
	// Its stdin and stdout are pipes to this test, for send() and line(); else both are /dev/null, as its stderr is.
	bool isSpokenTo = false;
	// Its stderr is kept for errors().
	bool keepsErrors = false;
	// The number a descriptor is to have in the program, and the one it has here.
	std::map<int, int> descriptors = {};
};

// A program that runs beside the test. It is killed with this object, and on Linux when the test ends in any other way.
class startedProgram {
public:
	explicit startedProgram(const Strings& command, const startOptions& options = {});
	// A copy of the test does the work and ends with the exit code it returns.
	explicit startedProgram(const std::function<int()>& work, const startOptions& options = {});
	// Sleeps, with these words among its arguments, for a test that looks for a process by them. It is a sh: its
	// command line is "/bin/sh -c 'sleep 60; exit' words...".
	static startedProgram sleeper(const Strings& words, const startOptions& options = {});

	startedProgram(startedProgram&& other) noexcept;
	startedProgram& operator=(startedProgram&& other) noexcept;
	~startedProgram();

	pid_t pid() const { return child; }
	std::string pidText() const { return std::to_string(child); }
	bool isRunning();
	void signal(int number) const;
	// SIGTERM, and a SIGKILL when it still runs a second later.
	process::ending stop();
	// Waits until it ends by itself; the exit is -1 when it does not within so many seconds.
	process::ending ending(double seconds = 30);

	void send(std::string_view text) const;
	void closeInput();
	// The next line of its output without the line end; nothing at the end, or when none comes in time.
	std::optional<std::string> line(double seconds = 60);
	// What is left of its output, until it closes it or the time is up.
	std::string rest(double seconds = 60);
	std::string errors() const;

private:
	pid_t child = -1;
	std::optional<process::ending> ended;
	int input = -1;
	int output = -1;
	int errorsFile = -1;
	std::string pending;

	void start(const std::function<int()>& work, const startOptions& options);
	void closeAll();
	bool takeMore(double deadline);
};
