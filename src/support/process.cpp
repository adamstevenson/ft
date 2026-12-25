#include "process.h"

#include "endingSignals.h"
#include "fail.h"
#include "files.h"
#include "temporaryFile.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#ifdef __linux__
#include <sys/prctl.h>
#include <sys/syscall.h>
#endif

extern char** environ;

namespace {
	constexpr std::size_t OUTPUT_BUFFER = 64 * 1024;
	// As much as a pipe holds on most systems.
	constexpr std::size_t PIPE_BYTES = 64 * 1024;
	constexpr double LONGEST_WAIT_MILLISECONDS = 1e9;
	// How often a child is looked at where the system cannot wake this process at its end.
	constexpr int LOOK_MILLISECONDS = 5;
	// How long a copy of this process may take to remove its files once it is asked to end. It needs a few milliseconds,
	// but a busy machine may give it no processor for a second and more.
	constexpr int LONGEST_CLEANUP_MILLISECONDS = 5000;
	// The shell's exit codes for a program that cannot be started.
	constexpr int NOT_EXECUTABLE = 126;
	constexpr int NOT_FOUND = 127;
	std::string pendingOutput;
	// Why stdout could not be written, '' while it can be.
	std::string outputProblem;
	std::string programPath;

	void closeEnd(int& descriptor) {
		if(descriptor >= 0) ::close(descriptor);
		descriptor = -1;
	}

	// Closes the ends it still has.
	struct pipePair {
		int read = -1;
		int write = -1;

		pipePair() = default;
		~pipePair() { close(); }
		pipePair(const pipePair&) = delete;
		pipePair& operator=(const pipePair&) = delete;

		bool open() {
			int ends[2];
			if(::pipe(ends) != 0) return false;
			read = ends[0];
			write = ends[1];
			process::keepToSelf(read);
			process::keepToSelf(write);
			return true;
		}

		void close() {
			closeEnd(read);
			closeEnd(write);
		}
	};

	// False when it cannot all be written, the reason in errno.
	bool writeOut(int descriptor, std::string_view text) {
		while(!text.empty()) {
			const ssize_t written = ::write(descriptor, text.data(), text.size());
			if(written < 0 && errno == EINTR) continue;
			if(written < 0 && errno == EAGAIN) {
				struct pollfd waiting = {descriptor, POLLOUT, 0};
				::poll(&waiting, 1, -1);
				continue;
			}
			if(written < 0) return false;
			text.remove_prefix(static_cast<std::size_t>(written));
		}
		return true;
	}

	// A reader that went away, as head does once it has its lines, is no failure.
	void writeOutput(std::string_view text) {
		if(!writeOut(STDOUT_FILENO, text) && errno != EPIPE) outputProblem = std::strerror(errno);
	}

	// As exec takes them. They point into the texts, which have to outlive them, so a temporary is refused.
	std::vector<char*> pointersTo(const Strings&& texts) = delete;
	std::vector<char*> pointersTo(const Strings& texts) {
		std::vector<char*> pointers;
		for(const std::string& text : texts) pointers.push_back(const_cast<char*>(text.c_str()));
		pointers.push_back(nullptr);
		return pointers;
	}

	// What a write to a pipe that nobody reads, or past the largest size a file may have, sends. It would end the
	// program. While they are ignored the write fails, and the reason can be told.
	constexpr int WRITE_SIGNALS[] = {SIGPIPE, SIGXFSZ};

	void ignoreWriteSignals() {
		for(const int signal : WRITE_SIGNALS) std::signal(signal, SIG_IGN);
	}

	// An ignored signal is inherited, and the programs this one starts are to have them as usual.
	void heedWriteSignals() {
		for(const int signal : WRITE_SIGNALS) std::signal(signal, SIG_DFL);
	}

	std::string cannotEnter(const std::string& folder) {
		return "cannot enter " + folder + ": " + std::strerror(errno);
	}

	// Asked before a copy is made, since a program that never ran has no exit code. '' is the current folder.
	bool canEnter(const std::string& folder) {
		if(folder.empty() || files::isExecutable(folder)) return true;
		files::setProblem(cannotEnter(folder));
		return false;
	}

	// Returns only when the program cannot be started.
	int becomeProgram(const process::call& call, char* const* arguments, char* const* environment) {
		if(!call.folder.empty() && ::chdir(call.folder.c_str()) != 0) {
			console::err(cannotEnter(call.folder) + "\n");
			return NOT_EXECUTABLE;
		}
		if(environment != nullptr) environ = const_cast<char**>(environment);
		heedWriteSignals();
		::execvp(arguments[0], arguments);
		const int problem = errno;
		console::err(std::string("cannot start ") + arguments[0] + ": " + std::strerror(problem) + "\n");
		if(problem == ENOENT) return NOT_FOUND;
		return NOT_EXECUTABLE;
	}

	void stop(pid_t child, const process::call& call) {
		if(call.stop) call.stop(child);
		if(call.leadsGroup) ::kill(-child, SIGKILL);
		::kill(child, SIGKILL);
	}

	// What endWithReader() set up; no function for a process that never called it.
	std::function<void(pid_t, int)> treeSignaller;
	pipePair signalsCaught;
	volatile std::sig_atomic_t isFollowing = 0;

	// While a child is followed its follower is told, as only that can stop the child.
	void catchSignal(int signal) {
		const int problem = errno;
		const char number = static_cast<char>(signal);
		if(isFollowing == 0 || ::write(signalsCaught.write, &number, 1) != 1) temporaryFile::removeAllAndEnd(signal);
		errno = problem;
	}

	// 0 for none.
	int caughtSignal() {
		char number = 0;
		if(::read(signalsCaught.read, &number, 1) != 1) return 0;
		return number;
	}

	void startFollowing() {
		if(treeSignaller) isFollowing = 1;
	}

	// A signal caught as the child ended is acted on here.
	void endFollowing() {
		isFollowing = 0;
		const int signal = caughtSignal();
		if(signal != 0) temporaryFile::removeAllAndEnd(signal);
	}

	// A copy of this process ends by a signal like any other.
	void forgetReader() {
		if(!treeSignaller) return;
		endingSignals::release();
		signalsCaught.close();
		treeSignaller = nullptr;
		isFollowing = 0;
	}

	// Tells when a child has ended, and leaves its exit code to be asked for.
	class childEnd {
	public:
		explicit childEnd(pid_t child) : child(child) {
#ifdef SYS_pidfd_open
			descriptor = static_cast<int>(::syscall(SYS_pidfd_open, child, 0));
#endif
		}
		~childEnd() { closeEnd(descriptor); }
		childEnd(const childEnd&) = delete;
		childEnd& operator=(const childEnd&) = delete;

		// Readable once the child has ended; -1 where the system has no such descriptor.
		int wakingEnd() const { return descriptor; }

		bool hasCome() const { return process::hasEnded(child); }

		void awaitFor(int milliseconds) const {
			for(int spent = 0; spent < milliseconds && !hasCome(); spent += LOOK_MILLISECONDS) {
				::poll(nullptr, 0, LOOK_MILLISECONDS);
			}
		}

	private:
		pid_t child;
		int descriptor = -1;
	};

	using taker = std::function<void(std::string_view)>;

	taker takerInto(std::string& text) {
		return [&text](std::string_view bytes) { text += bytes; };
	}

	// Moves bytes both ways until the child ends or the time is up.
	class conversation {
	public:
		// The call and the result must outlive the conversation.
		conversation(const process::call& call, process::result& result, int inputEnd, int outputEnd, int errorsEnd)
			: call(call), takeOutput(call.takeOutput), takeErrors(call.takeErrors),
				inputEnd(inputEnd), outputEnd(outputEnd), errorsEnd(errorsEnd) {
			if(call.input) input = *call.input;
			if(!takeOutput) takeOutput = takerInto(result.output);
			if(!takeErrors) takeErrors = takerInto(result.errors);
			// This fails only for an end that is not open, which nothing is read from or written to.
			for(const int end : {inputEnd, outputEnd, errorsEnd}) ::fcntl(end, F_SETFL, O_NONBLOCK);
			if(input.empty()) closeEnd(this->inputEnd);
		}

		~conversation() {
			closeEnd(inputEnd);
			closeEnd(outputEnd);
			closeEnd(errorsEnd);
		}

		// False when the time ran out first.
		bool lastsUntilEndOf(pid_t child) {
			const childEnd end(child);
			const auto started = std::chrono::steady_clock::now();
			int readerEnd = -1;
			if(treeSignaller) readerEnd = STDOUT_FILENO;
			enum { OUTPUT, ERRORS, INPUT, CHILD, READER, SIGNALS, COUNT };
			while(true) {
				const std::chrono::duration<double> spent = std::chrono::steady_clock::now() - started;
				if(call.timeout > 0 && spent.count() >= call.timeout) return end.hasCome();
				struct pollfd ends[COUNT] = {{outputEnd, POLLIN, 0}, {errorsEnd, POLLIN, 0}, {inputEnd, POLLOUT, 0},
					{end.wakingEnd(), POLLIN, 0}, {readerEnd, 0, 0}, {signalsCaught.read, POLLIN, 0}};
				if(::poll(ends, COUNT, longestWait(spent.count(), end)) < 0) continue;
				if(ends[READER].revents != 0 || ends[SIGNALS].revents != 0) endWith(child, end);
				if(ends[OUTPUT].revents != 0) receive(outputEnd, takeOutput);
				if(ends[ERRORS].revents != 0) receive(errorsEnd, takeErrors);
				if(ends[INPUT].revents != 0) send();
				if((ends[CHILD].revents != 0 || end.wakingEnd() < 0) && end.hasCome()) return true;
			}
		}

		// What still waits in the pipes of a child that has ended. A process it left running may hold them open, so the
		// end of the pipes is not waited for.
		void takeRest() {
			takeWaiting(outputEnd, takeOutput);
			takeWaiting(errorsEnd, takeErrors);
		}

	private:
		const process::call& call;
		taker takeOutput;
		taker takeErrors;
		std::string_view input;
		std::size_t sent = 0;
		int inputEnd;
		int outputEnd;
		int errorsEnd;

		// In milliseconds.
		int longestWait(double spent, const childEnd& end) const {
			double longest = LONGEST_WAIT_MILLISECONDS;
			if(end.wakingEnd() < 0) longest = LOOK_MILLISECONDS;
			if(call.timeout > 0) longest = std::min(longest, (call.timeout - spent) * 1000 + 1);
			return static_cast<int>(longest);
		}

		// Stops the child, then ends this process by the signal it caught, or as one whose reader has gone.
		void endWith(pid_t child, const childEnd& end) const {
			const bool isCopy = call.command.empty();
			if(isCopy) {
				treeSignaller(child, SIGTERM);
				end.awaitFor(LONGEST_CLEANUP_MILLISECONDS);
			}
			treeSignaller(child, SIGKILL);
			stop(child, call);
			int signal = caughtSignal();
			if(signal == 0) signal = SIGPIPE;
			temporaryFile::removeAllAndEnd(signal);
		}

		// How many bytes it took. The end is closed once nothing more can come through it.
		static std::size_t receive(int& end, const taker& take) {
			char buffer[PIPE_BYTES];
			const ssize_t received = ::read(end, buffer, sizeof(buffer));
			if(received == 0 || (received < 0 && errno != EINTR && errno != EAGAIN)) closeEnd(end);
			if(received <= 0) return 0;
			const std::size_t taken = static_cast<std::size_t>(received);
			take(std::string_view(buffer, taken));
			return taken;
		}

		// What is in the pipe now and no more, as a process left running may go on writing.
		static void takeWaiting(int& end, const taker& take) {
			int waiting = 0;
			if(end < 0 || ::ioctl(end, FIONREAD, &waiting) != 0) return;
			std::size_t left = static_cast<std::size_t>(waiting);
			while(left > 0 && end >= 0) left -= std::min(left, receive(end, take));
		}

		void send() {
			const ssize_t written = ::write(inputEnd, input.data() + sent, input.size() - sent);
			if(written > 0) sent += static_cast<std::size_t>(written);
			const bool isBroken = written < 0 && errno != EINTR && errno != EAGAIN;
			if(isBroken || sent == input.size()) closeEnd(inputEnd);
		}
	};

	// Starts the work in a process of its own and talks with it, as the call says, until it ends or the time is up.
	process::result talkWith(const std::function<int()>& work, const process::call& call) {
		process::result result;
		pipePair input;
		pipePair output;
		pipePair errors;
		if(!input.open() || !output.open() || !errors.open()) {
			files::setSystemProblem();
			return result;
		}
		process::streams streams = {input.read, output.write, errors.write};
		if(call.inputFile >= 0) streams.input = call.inputFile;
		if(call.mergesErrors) streams.errors = output.write;
		const pid_t parent = ::getpid();
		const pid_t child = process::start(streams, [&]() {
			process::endWithParent(parent);
			if(call.leadsGroup) ::setpgid(0, 0);
			for(pipePair* pair : {&input, &output, &errors}) pair->close();
			return work();
		});
		closeEnd(input.read);
		closeEnd(output.write);
		closeEnd(errors.write);
		conversation talk(call, result, std::exchange(input.write, -1), std::exchange(output.read, -1),
			std::exchange(errors.read, -1));
		if(child < 0) return result;
		result.started = true;
		startFollowing();
		result.timedOut = !talk.lastsUntilEndOf(child);
		if(result.timedOut) stop(child, call);
		const process::ending ending = process::endOf(child);
		endFollowing();
		talk.takeRest();
		result.exit = ending.exit;
		result.signal = ending.signal;
		return result;
	}

	// A pipe or file opened in the place of a missing stdin, stdout or stderr would be taken for it. /dev/null stands
	// there, opened the wrong way round, so that using it still fails.
	void fillStandardStreams() {
		for(const int stream : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO}) {
			if(::fcntl(stream, F_GETFD) >= 0) continue;
			int direction = O_RDONLY;
			if(stream == STDIN_FILENO) direction = O_WRONLY;
			// It gets the lowest free number, which is this stream's.
			if(::open("/dev/null", direction) < 0) return;
		}
	}
}

void process::begin(const std::string& startedAs) {
	ignoreWriteSignals();
	// An ignored signal is inherited, and with this one ignored no exit code of a program can be asked for.
	std::signal(SIGCHLD, SIG_DFL);
	fillStandardStreams();
	rememberOwnPath(startedAs);
}

process::result process::run(const call& call) {
	std::string program;
	if(!call.command.empty()) program = call.command[0];
	if(find(program).empty()) {
		files::setProblem("no program " + program + " on PATH");
		return result();
	}
	if(!canEnter(call.folder)) return result();
	const std::vector<char*> arguments = pointersTo(call.command);
	std::vector<char*> environment;
	if(call.environment) environment = pointersTo(*call.environment);
	char* const* givenEnvironment = nullptr;
	if(call.environment) givenEnvironment = environment.data();
	const auto work = [&]() { return becomeProgram(call, arguments.data(), givenEnvironment); };
	return talkWith(work, call);
}

process::result process::runCopy(const std::function<int()>& work, const std::string& input) {
	return talkWith(work, {.command = {}, .input = input});
}

pid_t process::start(const streams& streams, const std::function<int()>& work) {
	console::flush();
	const pid_t child = ::fork();
	if(child < 0) files::setSystemProblem();
	if(child != 0) return child;
	forgetReader();
	::dup2(streams.input, STDIN_FILENO);
	::dup2(streams.output, STDOUT_FILENO);
	::dup2(streams.errors, STDERR_FILENO);
	int exit = FT_ERROR;
	const std::optional<ftError> failure = failureOf([&]() { exit = work(); });
	if(failure) {
		console::err(failure->message + "\n");
		exit = failure->exitCode;
	}
	console::flush();
	::_exit(exit);
}

void process::endWithParent([[maybe_unused]] pid_t parent) {
#ifdef __linux__
	::prctl(PR_SET_PDEATHSIG, SIGKILL);
	if(::getppid() != parent) ::_exit(NOT_FOUND);
#endif
}

bool process::hasEnded(pid_t child) {
	siginfo_t ended = {};
	const int answer = ::waitid(P_PID, static_cast<id_t>(child), &ended, WEXITED | WNOHANG | WNOWAIT);
	return answer != 0 || ended.si_pid != 0;
}

process::ending process::endOf(pid_t child) {
	int status = 0;
	pid_t ended = -1;
	do {
		ended = ::waitpid(child, &status, 0);
	} while(ended < 0 && errno == EINTR);
	if(ended < 0) return {};
	return endingOf(status);
}

process::ending process::endingOf(int status) {
	ending ending;
	if(WIFEXITED(status)) ending.exit = WEXITSTATUS(status);
	if(!WIFSIGNALED(status)) return ending;
	ending.signal = WTERMSIG(status);
	ending.exit = 128 + ending.signal;
	return ending;
}

std::string process::find(const std::string& name) {
	if(text::contains(name, "/")) {
		if(files::isFile(name) && files::isExecutable(name)) return name;
		return "";
	}
	for(const std::string& folder : text::split(":", environmentValue("PATH"))) {
		const std::string path = folder + "/" + name;
		if(!name.empty() && files::isFile(path) && files::isExecutable(path)) return path;
	}
	return "";
}

std::string process::environmentValue(const std::string& name) {
	const char* value = std::getenv(name.c_str());
	if(value == nullptr) return "";
	return value;
}

void process::rememberOwnPath(const std::string& startedAs) {
	const std::string found = find(startedAs);
	programPath = files::resolved(found).value_or(found);
}

const std::string& process::ownPath() {
	return programPath;
}

void process::endWithReader(const std::function<void(pid_t root, int signal)>& signalTree) {
	if(!signalsCaught.open()) return;
	for(const int end : {signalsCaught.read, signalsCaught.write}) {
		if(::fcntl(end, F_SETFL, O_NONBLOCK) != 0) return;
	}
	treeSignaller = signalTree;
	endingSignals::catchWith(catchSignal);
}

void process::keepToSelf(int descriptor) {
	::fcntl(descriptor, F_SETFD, FD_CLOEXEC);
}

void process::become(const std::string& path, const Strings& arguments) {
	console::flush();
	temporaryFile::removeAll();
	Strings command = arguments;
	command.insert(command.begin(), path);
	heedWriteSignals();
	::execv(path.c_str(), pointersTo(command).data());
	files::setSystemProblem();
	ignoreWriteSignals();
}

void console::out(std::string_view text) {
	if(pendingOutput.size() + text.size() > OUTPUT_BUFFER) flush();
	if(text.size() >= OUTPUT_BUFFER) {
		writeOutput(text);
	} else {
		pendingOutput += text;
	}
}

void console::err(std::string_view text) {
	flush();
	writeOut(STDERR_FILENO, text);
}

void console::flush() {
	writeOutput(pendingOutput);
	pendingOutput.clear();
}

int console::finish(const std::string& program, int exitCode) {
	flush();
	if(outputProblem.empty()) return exitCode;
	err(program + ": cannot write the output: " + outputProblem + "\n");
	return FT_ERROR;
}

void console::outNow(std::string_view text) {
	writeOut(STDOUT_FILENO, text);
}

std::string console::input() {
	std::optional<std::string> given = files::readOpened(STDIN_FILENO);
	if(!given) fail("cannot read stdin: " + files::lastProblem());
	return std::move(*given);
}
