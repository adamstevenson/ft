#include "spokenProcess.h"

#include "endingSignals.h"
#include "files.h"
#include "interruption.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <utility>

namespace {
	constexpr std::size_t PIPE_BYTES = 64 * 1024;
	// How often a silent process is looked at: one that has ended may have left its output open in another.
	constexpr int LOOK_MILLISECONDS = 200;
	constexpr double SECONDS_TO_END = 5;
	constexpr double SECONDS_AFTER_A_SIGNAL = 1;

	void closeEnd(int& descriptor) {
		if(descriptor >= 0) ::close(descriptor);
		descriptor = -1;
	}

	bool isToTryAgain(int problem) {
		return problem == EINTR || problem == EAGAIN;
	}

	double steadySeconds() {
		return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}
}

spokenProcess::spokenProcess(const std::function<int()>& work, const std::string& errorsPath) {
	int errors = ::open(errorsPath.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
	if(errors < 0) {
		files::setSystemProblem();
		return;
	}
	int toChild[2] = {-1, -1};
	int fromChild[2] = {-1, -1};
	if(openPipes(toChild, fromChild)) {
		const pid_t parent = ::getpid();
		child = process::start({toChild[0], fromChild[1], errors}, [&] {
			::setpgid(0, 0);
			endingSignals::release();
			process::endWithParent(parent);
			return work();
		});
	}
	for(int* end : {&toChild[0], &fromChild[1], &errors}) closeEnd(*end);
	input = toChild[1];
	output = fromChild[0];
	if(isStarted()) return;
	closeEnd(input);
	closeEnd(output);
}

spokenProcess::~spokenProcess() {
	end();
}

bool spokenProcess::openPipes(int (&toChild)[2], int (&fromChild)[2]) const {
	if(::pipe(toChild) != 0 || ::pipe(fromChild) != 0) {
		files::setSystemProblem();
		return false;
	}
	for(const int end : {toChild[0], toChild[1], fromChild[0], fromChild[1]}) process::keepToSelf(end);
	for(const int end : {toChild[1], fromChild[0]}) {
		if(::fcntl(end, F_SETFL, O_NONBLOCK) == 0) continue;
		files::setSystemProblem();
		return false;
	}
	return true;
}

// False when there is nothing left to wait for.
bool spokenProcess::awaitReady(int descriptor, short events, double latest) const {
	while(interruption::signal() == 0 && steadySeconds() < latest) {
		struct pollfd ends[] = {{descriptor, events, 0}, {interruption::descriptor(), POLLIN, 0}};
		const int ready = ::poll(ends, 2, LOOK_MILLISECONDS);
		if(ready > 0 && ends[0].revents != 0) return true;
		// Asked once more, as it may have written its last words since.
		if(ready == 0 && process::hasEnded(child)) return ::poll(ends, 1, 0) > 0;
	}
	return false;
}

bool spokenProcess::send(std::string_view text) {
	while(!text.empty()) {
		if(input < 0 || !awaitReady(input, POLLOUT)) return false;
		const ssize_t written = ::write(input, text.data(), text.size());
		if(written < 0 && isToTryAgain(errno)) continue;
		if(written < 0) {
			files::setSystemProblem();
			return false;
		}
		text.remove_prefix(static_cast<std::size_t>(written));
	}
	return true;
}

std::optional<std::string> spokenProcess::line(double mostSeconds) {
	const double latest = steadySeconds() + mostSeconds;
	std::size_t searched = 0;
	while(true) {
		const std::size_t end = pending.find('\n', searched);
		if(end != std::string::npos) {
			std::string line = pending.substr(0, end);
			pending.erase(0, end + 1);
			return line;
		}
		searched = pending.size();
		if(!takeMore(latest)) break;
	}
	if(pending.empty()) return std::nullopt;
	return std::exchange(pending, "");
}

// False at the end of the output, or of the time.
bool spokenProcess::takeMore(double latest) {
	while(output >= 0 && awaitReady(output, POLLIN, latest)) {
		char buffer[PIPE_BYTES];
		const ssize_t received = ::read(output, buffer, sizeof(buffer));
		if(received > 0) {
			pending.append(buffer, static_cast<std::size_t>(received));
			return true;
		}
		if(received < 0 && isToTryAgain(errno)) continue;
		if(received < 0) files::setSystemProblem();
		closeEnd(output);
	}
	return false;
}

void spokenProcess::awaitEnd(double seconds) const {
	constexpr int STEP_MILLISECONDS = 5;
	for(double waited = 0; waited < seconds * 1000 && !process::hasEnded(child); waited += STEP_MILLISECONDS) {
		::poll(nullptr, 0, STEP_MILLISECONDS);
	}
}

process::ending spokenProcess::end() {
	if(ended || !isStarted()) return ended.value_or(process::ending());
	closeEnd(input);
	if(interruption::signal() == 0) awaitEnd(SECONDS_TO_END);
	if(!process::hasEnded(child)) {
		::kill(child, SIGTERM);
		awaitEnd(SECONDS_AFTER_A_SIGNAL);
	}
	::kill(-child, SIGKILL);
	closeEnd(output);
	ended = process::endOf(child);
	return *ended;
}
