#include "startedProgram.h"

#include "fail.h"
#include "files.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>
#ifdef __linux__
#include <sys/prctl.h>
#endif

extern char** environ;

namespace {
	constexpr int NOT_STARTED = 127;
	constexpr int PIPE_BYTES = 65536;
	constexpr double GRACE_SECONDS = 1;

	std::vector<char*> pointersTo(const Strings& texts) {
		std::vector<char*> pointers;
		for(const std::string& text : texts) pointers.push_back(const_cast<char*>(text.c_str()));
		pointers.push_back(nullptr);
		return pointers;
	}

	int becomeProgram(const Strings& command) {
		const std::vector<char*> arguments = pointersTo(command);
		::execvp(arguments[0], arguments.data());
		return NOT_STARTED;
	}

	// An error of the work ends the copy of the test here, before it goes on as the test.
	int exitOf(const std::function<int()>& work) {
		int exit = NOT_STARTED;
		const std::optional<ftError> failure = failureOf([&]() { exit = work(); });
		if(failure) console::err(failure->message + "\n");
		return exit;
	}

	void closeEnd(int& descriptor) {
		if(descriptor >= 0) ::close(descriptor);
		descriptor = -1;
	}

	// What was opened or started, unless the system refused. The test would else blame the program for a wrong answer.
	int obtained(int number, const std::string& what) {
		if(number < 0) fail("no " + what + " for the test: " + std::strerror(errno));
		return number;
	}

	std::array<int, 2> openPipe() {
		std::array<int, 2> ends = {-1, -1};
		obtained(::pipe2(ends.data(), O_CLOEXEC), "pipe");
		return ends;
	}

	int openQuiet() {
		return obtained(::open("/dev/null", O_RDWR | O_CLOEXEC), "/dev/null");
	}

	// An open file with no name, for its stderr: a pipe nobody reads would stall it.
	int openUnnamed() {
		const std::string path = files::newTemporary(files::temporaryFolder(), "errors-");
		const int descriptor = obtained(::open(path.c_str(), O_RDWR | O_APPEND | O_CLOEXEC), "file");
		files::removeFile(path);
		return descriptor;
	}

	// Moved out of the way first, as a number wanted may be that of another one to be moved.
	void giveDescriptors(const std::map<int, int>& wanted) {
		constexpr int OUT_OF_THE_WAY = 100;
		std::map<int, int> moved;
		for(const auto& [number, own] : wanted) moved[number] = ::fcntl(own, F_DUPFD_CLOEXEC, OUT_OF_THE_WAY);
		for(const auto& [number, own] : moved) ::dup2(own, number);
	}
}

startedProgram::startedProgram(const Strings& command, const startOptions& options) {
	start([&command]() { return becomeProgram(command); }, options);
}

startedProgram::startedProgram(const std::function<int()>& work, const startOptions& options) {
	start(work, options);
}

startedProgram startedProgram::sleeper(const Strings& words, const startOptions& options) {
	Strings command = {"/bin/sh", "-c", "sleep 60; exit"};
	command.insert(command.end(), words.begin(), words.end());
	startedProgram started(command, options);
	const std::string shown = "/proc/" + started.pidText() + "/cmdline";
	waitFor([&shown]() { return text::contains(files::read(shown).value_or(""), "sleep 60"); });
	return started;
}

startedProgram::startedProgram(startedProgram&& other) noexcept {
	*this = std::move(other);
}

startedProgram& startedProgram::operator=(startedProgram&& other) noexcept {
	std::swap(child, other.child);
	std::swap(ended, other.ended);
	std::swap(input, other.input);
	std::swap(output, other.output);
	std::swap(errorsFile, other.errorsFile);
	std::swap(pending, other.pending);
	return *this;
}

startedProgram::~startedProgram() {
	closeAll();
	if(child > 0 && isRunning()) {
		signal(SIGKILL);
		ending();
	}
}

void startedProgram::start(const std::function<int()>& work, const startOptions& options) {
	std::map<int, int> given = options.descriptors;
	int quiet = openQuiet();
	std::array<int, 2> toProgram = {-1, -1};
	std::array<int, 2> fromProgram = {-1, -1};
	if(options.isSpokenTo) {
		toProgram = openPipe();
		fromProgram = openPipe();
	}
	if(options.keepsErrors) errorsFile = openUnnamed();
	given.try_emplace(STDIN_FILENO, quiet);
	if(options.isSpokenTo) given[STDIN_FILENO] = toProgram[0];
	given.try_emplace(STDOUT_FILENO, quiet);
	if(options.isSpokenTo) given[STDOUT_FILENO] = fromProgram[1];
	given.try_emplace(STDERR_FILENO, quiet);
	if(options.keepsErrors) given[STDERR_FILENO] = errorsFile;

	const pid_t parent = ::getpid();
	child = obtained(::fork(), "process");
	if(child == 0) {
#ifdef __linux__
		::prctl(PR_SET_PDEATHSIG, SIGKILL);
#endif
		if(::getppid() != parent) ::_exit(NOT_STARTED);
		giveDescriptors(given);
		std::signal(SIGPIPE, SIG_DFL);
		if(!options.folder.empty() && ::chdir(options.folder.c_str()) != 0) ::_exit(NOT_STARTED);
		std::vector<char*> environment;
		if(options.environment) {
			environment = pointersTo(*options.environment);
			environ = environment.data();
		}
		::_exit(exitOf(work));
	}
	closeEnd(quiet);
	closeEnd(toProgram[0]);
	closeEnd(fromProgram[1]);
	input = toProgram[1];
	output = fromProgram[0];
}

void startedProgram::closeAll() {
	closeEnd(input);
	closeEnd(output);
	closeEnd(errorsFile);
}

bool startedProgram::isRunning() {
	if(ended || child <= 0) return false;
	int status = 0;
	if(::waitpid(child, &status, WNOHANG) != child) return true;
	ended = process::ending();
	if(WIFEXITED(status)) ended->exit = WEXITSTATUS(status);
	if(WIFSIGNALED(status)) {
		ended->signal = WTERMSIG(status);
		ended->exit = 128 + ended->signal;
	}
	return false;
}

void startedProgram::signal(int number) const {
	if(child > 0 && !ended) ::kill(child, number);
}

process::ending startedProgram::stop() {
	signal(SIGTERM);
	if(ending(GRACE_SECONDS).exit >= 0) return *ended;
	signal(SIGKILL);
	return ending();
}

process::ending startedProgram::ending(double seconds) {
	waitFor([this]() { return !isRunning(); }, seconds);
	return ended.value_or(process::ending());
}

void startedProgram::send(std::string_view text) const {
	while(!text.empty()) {
		const ssize_t written = ::write(input, text.data(), text.size());
		if(written < 0 && errno == EINTR) continue;
		if(written < 0) return;
		text.remove_prefix(static_cast<std::size_t>(written));
	}
}

void startedProgram::closeInput() {
	closeEnd(input);
}

bool startedProgram::takeMore(double deadline) {
	const double left = std::max(0.0, deadline - wallClock::preciseNow());
	struct pollfd waiting = {output, POLLIN, 0};
	if(output < 0 || ::poll(&waiting, 1, static_cast<int>(left * 1000)) <= 0) return false;
	std::string bytes(PIPE_BYTES, '\0');
	const ssize_t received = ::read(output, bytes.data(), bytes.size());
	if(received <= 0) return false;
	pending.append(bytes, 0, static_cast<std::size_t>(received));
	return true;
}

std::optional<std::string> startedProgram::line(double seconds) {
	const double deadline = wallClock::preciseNow() + seconds;
	std::size_t end = pending.find('\n');
	while(end == std::string::npos && takeMore(deadline)) end = pending.find('\n');
	if(end == std::string::npos) return std::nullopt;
	std::string line = pending.substr(0, end);
	pending.erase(0, end + 1);
	return line;
}

std::string startedProgram::rest(double seconds) {
	const double deadline = wallClock::preciseNow() + seconds;
	while(takeMore(deadline)) continue;
	return std::exchange(pending, "");
}

std::string startedProgram::errors() const {
	if(errorsFile < 0) return "";
	::lseek(errorsFile, 0, SEEK_SET);
	return files::readOpened(errorsFile).value_or("");
}
