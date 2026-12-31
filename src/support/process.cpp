#include "process.h"

#include "endingSignals.h"
#include "fail.h"
#include "files.h"
#include "temporaryFile.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <new>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <thread>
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
	// How long a program may take to end once it was killed. One that this process may not kill is left running then.
	constexpr int LONGEST_STOP_MILLISECONDS = 2000;
	// How long this process, once it is to end, waits for the threads that stop their children.
	constexpr std::chrono::seconds LONGEST_ENDING(10);
	// The shell's exit codes for a program that cannot be started.
	constexpr int NOT_EXECUTABLE = 126;
	constexpr int NOT_FOUND = 127;
	// Guarded by sharedState(), as outputProblem is.
	std::string pendingOutput;
	// Why stdout could not be written, '' while it can be.
	std::string outputProblem;
	std::string programPath;
	thread_local const process::childWatcher* watcher = nullptr;

	using stateHeld = std::lock_guard<std::recursive_mutex>;

	// A program that could not be stopped, and who is to be told once it has ended: nullptr for nobody.
	struct leftChild {
		pid_t pid;
		const process::childWatcher* watcher;
	};
	// Guarded by sharedState(). A copy of this process has none.
	std::vector<leftChild> leftChildren;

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
			if(!process::openPipe(ends)) return false;
			read = ends[0];
			write = ends[1];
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

	// The path as the system finds it from the folder; '' for the current one.
	std::string placedIn(const std::string& folder, const std::string& path) {
		if(text::startsWith(path, "/")) return path;
		std::string start = folder;
		if(!text::startsWith(start, "/")) {
			start = files::currentFolder();
			// One that was removed has no path, but its files can still be named from it.
			if(start.empty()) start = ".";
			if(!folder.empty()) start += "/" + folder;
		}
		if(path.empty() || path == ".") return start;
		return start + "/" + path;
	}

	bool isProgram(const std::string& path) {
		return files::isFile(path) && files::isExecutable(path);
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

	// What endWithReader() set up. A thread of its own waits for the reason to end, tells the followers and ends the
	// process once they have stopped their children.
	struct endingWatch {
		std::function<void(pid_t, int)> signalTree;
		// The numbers of the signals that were caught.
		pipePair caught;
		// Readable from the moment the process is to end, as nobody takes out what is written there.
		pipePair announced;
		// How many threads have a child they stop before that.
		std::atomic<int> followers = 0;
	};

	// None for a process that never called endWithReader(). It is never destroyed, as its thread lasts as long as the
	// process does.
	std::atomic<endingWatch*> ownWatch = nullptr;

	// A pipe too full for another one holds enough signals to end by.
	void catchSignal(int signal) {
		const int problem = errno;
		const char number = static_cast<char>(signal);
		[[maybe_unused]] const ssize_t written = ::write(ownWatch.load()->caught.write, &number, 1);
		errno = problem;
	}

	// Waits for a signal, or for the loss of the reader of stdout, which counts as a SIGPIPE.
	int reasonToEnd(const endingWatch& watch) {
		int readerEnd = STDOUT_FILENO;
		while(true) {
			struct pollfd ends[] = {{watch.caught.read, POLLIN, 0}, {readerEnd, 0, 0}};
			if(::poll(ends, 2, -1) < 0) continue;
			char number = 0;
			if(::read(watch.caught.read, &number, 1) == 1) return number;
			if((ends[1].revents & (POLLERR | POLLHUP)) != 0) return SIGPIPE;
			// An end that is not open has no reader to lose.
			if(ends[1].revents != 0) readerEnd = -1;
		}
	}

	// Leaves sharedState() to this thread, so nobody starts another child, unless the time is up first.
	void awaitFollowers(const endingWatch& watch) {
		const auto latest = std::chrono::steady_clock::now() + LONGEST_ENDING;
		while(std::chrono::steady_clock::now() < latest) {
			if(process::sharedState().try_lock()) {
				if(watch.followers == 0) return;
				process::sharedState().unlock();
			}
			::poll(nullptr, 0, LOOK_MILLISECONDS);
		}
	}

	[[noreturn]] void endWhenTold(const endingWatch& watch) {
		const int signal = reasonToEnd(watch);
		// Without the word to them the followers do not stop their children, and there is nothing to wait for.
		if(writeOut(watch.announced.write, ".")) awaitFollowers(watch);
		temporaryFile::removeAllAndEnd(signal);
	}

	// A thread that has a child, or is about to start one, is counted while this lives.
	class follower {
	public:
		follower() : watch(ownWatch) {
			if(watch != nullptr) watch->followers++;
		}
		~follower() {
			if(watch != nullptr) watch->followers--;
		}
		follower(const follower&) = delete;
		follower& operator=(const follower&) = delete;

		// Readable once the process is to end; -1 where nobody tells.
		int wakingEnd() const {
			if(watch == nullptr) return -1;
			return watch->announced.read;
		}

		// These two are only for one that was woken.
		void signalTree(pid_t child, int signal) const { watch->signalTree(child, signal); }

		[[noreturn]] void leave() const {
			watch->followers--;
			endingSignals::awaitEnd();
		}

	private:
		endingWatch* watch;
	};

	// A copy of this process ends by a signal like any other. It does not have the thread, which may have been at any
	// point, so only the ends of the pipes are given up.
	void forgetReader() {
		endingWatch* const watch = ownWatch;
		if(watch == nullptr) return;
		endingSignals::release();
		ownWatch = nullptr;
		watch->caught.close();
		watch->announced.close();
	}

	// A copy does not become another program, which would close what is not for it: it would keep the pipes of other
	// threads open, and who reads one of them would wait for its end.
	void closeAllButStreams() {
		constexpr int FIRST = STDERR_FILENO + 1;
#ifdef SYS_close_range
		if(::syscall(SYS_close_range, FIRST, ~0U, 0) == 0) return;
#endif
		std::optional<Strings> open = files::names("/proc/self/fd");
		if(!open) open = files::names("/dev/fd");
		for(const std::string& name : open.value_or(Strings())) {
			const int descriptor = static_cast<int>(text::toInteger(name));
			if(descriptor >= FIRST) ::close(descriptor);
		}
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
		// The call, the result and the follower must outlive the conversation.
		conversation(const process::call& call, process::result& result, const follower& follows, int inputEnd,
			int outputEnd, int errorsEnd)
			: call(call), follows(follows), takeOutput(call.takeOutput), takeErrors(call.takeErrors),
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
			enum { OUTPUT, ERRORS, INPUT, CHILD, ENDING, COUNT };
			while(true) {
				const std::chrono::duration<double> spent = std::chrono::steady_clock::now() - started;
				if(call.timeout > 0 && spent.count() >= call.timeout) return end.hasCome();
				struct pollfd ends[COUNT] = {{outputEnd, POLLIN, 0}, {errorsEnd, POLLIN, 0}, {inputEnd, POLLOUT, 0},
					{end.wakingEnd(), POLLIN, 0}, {follows.wakingEnd(), POLLIN, 0}};
				if(::poll(ends, COUNT, longestWait(spent.count(), end)) < 0) continue;
				if(ends[ENDING].revents != 0) endWith(child, end);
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
		const follower& follows;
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

		// Stops the child of a process that is to end. This thread does not go on, or it would answer with what a
		// stopped child left.
		[[noreturn]] void endWith(pid_t child, const childEnd& end) const {
			const bool isCopy = call.command.empty();
			if(isCopy) {
				follows.signalTree(child, SIGTERM);
				end.awaitFor(LONGEST_CLEANUP_MILLISECONDS);
			}
			follows.signalTree(child, SIGKILL);
			stop(child, call);
			follows.leave();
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

	void tell(const std::function<void(pid_t)>& listener, pid_t child) {
		if(listener) listener(child);
	}

	// The exit code stays there for endOf().
	void awaitEndOf(pid_t child) {
		siginfo_t ended = {};
		while(::waitid(P_PID, static_cast<id_t>(child), &ended, WEXITED | WNOWAIT) != 0 && errno == EINTR) continue;
	}

	// Whether it has ended soon after.
	bool isStopped(pid_t child, const process::call& call) {
		stop(child, call);
		const childEnd end(child);
		end.awaitFor(LONGEST_STOP_MILLISECONDS);
		return end.hasCome();
	}

	void leaveRunning(pid_t child) {
		const stateHeld held(process::sharedState());
		leftChildren.push_back({child, watcher});
	}

	// Asks for the exit codes of those left that have ended meanwhile, or their pids would never be free again. One with
	// a watcher waits for the thread which that one watches.
	void collectLeft() {
		std::vector<leftChild> ended;
		{
			const stateHeld held(process::sharedState());
			const auto first = std::partition(leftChildren.begin(), leftChildren.end(), [](const leftChild& left) {
				const bool isOurs = left.watcher == nullptr || left.watcher == watcher;
				return !isOurs || !process::hasEnded(left.pid);
			});
			ended.assign(first, leftChildren.end());
			leftChildren.erase(first, leftChildren.end());
		}
		for(const leftChild& left : ended) {
			if(left.watcher != nullptr) tell(left.watcher->ended, left.pid);
			process::endOf(left.pid);
		}
	}

	// Starts the work in a process of its own and talks with it, as the call says, until it ends or the time is up.
	process::result talkWith(const std::function<int()>& work, const process::call& call) {
		collectLeft();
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
		// From before the start, so this process does not end between that and the first look at the child.
		const follower follows;
		const pid_t parent = ::getpid();
		const pid_t child = process::start(streams, [&]() {
			process::endWithParent(parent);
			if(call.leadsGroup && ::setsid() < 0) {
				console::err(std::string("cannot start a session: ") + std::strerror(errno) + "\n");
				return NOT_EXECUTABLE;
			}
			// A program keeps what this process was given for it, such as the /dev/fd/63 of a shell.
			if(call.command.empty()) closeAllButStreams();
			return work();
		});
		closeEnd(input.read);
		closeEnd(output.write);
		closeEnd(errors.write);
		conversation talk(call, result, follows, std::exchange(input.write, -1), std::exchange(output.read, -1),
			std::exchange(errors.read, -1));
		if(child < 0) return result;
		result.started = true;
		result.pid = child;
		if(watcher != nullptr) tell(watcher->started, child);
		result.timedOut = !talk.lastsUntilEndOf(child);
		if(result.timedOut) result.stillRuns = !isStopped(child, call);
		if(result.stillRuns) {
			leaveRunning(child);
			talk.takeRest();
			return result;
		}
		awaitEndOf(child);
		if(watcher != nullptr) tell(watcher->ended, child);
		const process::ending ending = process::endOf(child);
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
	if(find(program, call.folder).empty()) {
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
	std::unique_lock<std::recursive_mutex> held(sharedState());
	console::flush();
	// A signal for the copy waits until it has none of the handlers that speak for this process.
	const endingSignals::allHeld untilSettled;
	const pid_t child = ::fork();
	if(child < 0) files::setSystemProblem();
	if(child != 0) return child;
	// It is held by the thread that made the copy, and the only thread here has another number, so it could neither give
	// it back nor take it. This never leaves the scopes it is in, so nothing gives back the old one.
	held.release();
	new (&sharedState()) std::recursive_mutex;
	watcher = nullptr;
	leftChildren.clear();
	forgetReader();
	endingSignals::holdNone();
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

std::string process::find(const std::string& name, const std::string& folder) {
	if(text::contains(name, "/")) {
		std::string path = name;
		if(!folder.empty()) path = placedIn(folder, name);
		if(isProgram(path)) return path;
		return "";
	}
	const std::string entries = environmentValue("PATH");
	// Without a PATH there is no entry, not one that is empty.
	if(name.empty() || entries.empty()) return "";
	for(const std::string& entry : text::split(":", entries)) {
		const std::string path = placedIn(folder, entry) + "/" + name;
		if(isProgram(path)) return path;
	}
	return "";
}

std::string process::environmentValue(const std::string& name) {
	const stateHeld held(sharedState());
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
	auto prepared = std::make_unique<endingWatch>();
	prepared->signalTree = signalTree;
	if(!prepared->caught.open() || !prepared->announced.open()) return;
	for(const int end : {prepared->caught.read, prepared->caught.write}) {
		if(::fcntl(end, F_SETFL, O_NONBLOCK) != 0) return;
	}
	// The thread blocks every signal, so a handler never runs on it.
	const endingSignals::allHeld untilWatched;
	const endingWatch& watch = *prepared;
	// Where the system allows no other thread, a signal ends the process as one that never called this.
	if(failureOf([&watch]() { std::thread([&watch]() { endWhenTold(watch); }).detach(); })) return;
	ownWatch = prepared.release();
	endingSignals::catchWith(catchSignal);
}

void process::keepToSelf(int descriptor) {
	::fcntl(descriptor, F_SETFD, FD_CLOEXEC);
}

bool process::openPipe(int (&ends)[2]) {
#ifdef __APPLE__
	// There is no pipe2(), so at least no copy is made in between.
	const stateHeld held(sharedState());
	if(::pipe(ends) != 0) return false;
	for(const int end : ends) keepToSelf(end);
	return true;
#else
	return ::pipe2(ends, O_CLOEXEC) == 0;
#endif
}

void process::watchChildren(const childWatcher* told) {
	if(told == watcher) return;
	if(watcher != nullptr) {
		// It may be gone by the time that those it knows of end.
		const stateHeld held(sharedState());
		for(leftChild& left : leftChildren) {
			if(left.watcher == watcher) left.watcher = nullptr;
		}
	}
	watcher = told;
}

// Never destroyed, as other threads may still run while the program ends.
#ifdef __GTHREAD_RECURSIVE_MUTEX_INIT
// Ready before any code runs, as the setup of every static inside a function takes it. See staticSetup.cpp.
static constinit std::recursive_mutex commonState;
static_assert(std::is_trivially_destructible_v<std::recursive_mutex>, "it has to outlive every thread");

std::recursive_mutex& process::sharedState() {
	return commonState;
}
#else
std::recursive_mutex& process::sharedState() {
	static std::recursive_mutex& state = *new std::recursive_mutex;
	return state;
}
#endif

void process::become(const std::string& path, const Strings& arguments) {
	// execvp() would look for it on PATH.
	if(!text::contains(path, "/")) {
		errno = ENOENT;
		files::setSystemProblem();
		return;
	}
	const stateHeld held(sharedState());
	console::flush();
	temporaryFile::removeAll();
	Strings command = arguments;
	command.insert(command.begin(), path);
	heedWriteSignals();
	::execvp(path.c_str(), pointersTo(command).data());
	files::setSystemProblem();
	ignoreWriteSignals();
}

void console::out(std::string_view text) {
	const stateHeld held(process::sharedState());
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
	const stateHeld held(process::sharedState());
	writeOutput(pendingOutput);
	pendingOutput.clear();
}

int console::finish(const std::string& program, int exitCode) {
	const stateHeld held(process::sharedState());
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
