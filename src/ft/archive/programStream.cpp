#include "programStream.h"

#include "fail.h"
#include "files.h"
#include "process.h"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <spawn.h>
#include <unistd.h>

extern char** environ;

namespace {
	// The program heeds a broken pipe, which this process ignores.
	class heedingPipes {
	public:
		heedingPipes() {
			sigset_t signals;
			::sigemptyset(&signals);
			::sigaddset(&signals, SIGPIPE);
			failed = ::posix_spawnattr_init(&attributes);
			isMade = failed == 0;
			if(failed == 0) failed = ::posix_spawnattr_setsigdefault(&attributes, &signals);
			if(failed == 0) failed = ::posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGDEF);
		}
		~heedingPipes() {
			if(isMade) ::posix_spawnattr_destroy(&attributes);
		}
		heedingPipes(const heedingPipes&) = delete;
		heedingPipes& operator=(const heedingPipes&) = delete;

		const posix_spawnattr_t* get() const { return &attributes; }
		// 0, or the errno of what went wrong.
		int problem() const { return failed; }

	private:
		int failed = 0;
		bool isMade = false;
		posix_spawnattr_t attributes;
	};

	// 0 for started, else the errno of what went wrong.
	int start(const Strings& command, int output, const std::string& complaints, pid_t& program) {
		std::vector<char*> arguments;
		for(const std::string& argument : command) arguments.push_back(const_cast<char*>(argument.c_str()));
		arguments.push_back(nullptr);
		const heedingPipes attributes;
		if(attributes.problem() != 0) return attributes.problem();
		posix_spawn_file_actions_t actions;
		int problem = ::posix_spawn_file_actions_init(&actions);
		if(problem != 0) return problem;
		problem = ::posix_spawn_file_actions_adddup2(&actions, output, STDOUT_FILENO);
		if(problem == 0) {
			problem = ::posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, complaints.c_str(), O_WRONLY, 0);
		}
		char** words = arguments.data();
		// The environment it is given is not to change meanwhile.
		const std::lock_guard<std::recursive_mutex> held(process::sharedState());
		if(problem == 0) problem = ::posix_spawnp(&program, words[0], &actions, attributes.get(), words, environ);
		::posix_spawn_file_actions_destroy(&actions);
		return problem;
	}
}

programStream::programStream(const Strings& command) : complaints("ft-program-") {
	if(complaints.path().empty()) {
		fail("cannot make a temporary file for what " + command[0] + " says: " + files::lastProblem());
	}
	int ends[2];
	if(!process::openPipe(ends)) {
		files::setSystemProblem();
		fail("could not start " + command[0] + ": " + files::lastProblem());
	}
	const int problem = start(command, ends[1], complaints.path(), program);
	::close(ends[1]);
	printed = ends[0];
	if(problem == 0) return;
	::close(printed);
	fail("could not start " + command[0] + ": " + std::strerror(problem));
}

programStream::~programStream() {
	end();
}

int programStream::finish() {
	while(!chunk().empty()) continue;
	return end();
}

int programStream::end() {
	if(printed >= 0) ::close(printed);
	printed = -1;
	if(program < 0) return 0;
	const int exit = process::endOf(program).exit;
	program = -1;
	return exit;
}

std::string programStream::said() const {
	return text::trim(files::read(complaints.path()).value_or(""));
}

long long programStream::fill(char* into, std::size_t size) {
	while(true) {
		const ssize_t received = ::read(printed, into, size);
		if(received < 0 && errno == EINTR) continue;
		if(received < 0) files::setSystemProblem();
		return received;
	}
}
