#include "clientRequests.h"

#include "byteStream.h"
#include "callCancel.h"
#include "procTable.h"
#include "text.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <unistd.h>

namespace {
	using namespace std::chrono_literals;

	// How long a ping waits for the requests before it, so that replies to quick ones keep their order. A request that
	// has run that long is not quick, and holds up no further ping.
	constexpr auto PING_PATIENCE = 1s;
	// How long a program that is asked to end may take before it is killed. One of ft's own needs a few milliseconds to
	// remove its files, but a busy machine may give it no processor for a second and more.
	constexpr auto CLEANUP_TIME = 5s;
	// How often what a call started since the last look is stopped too.
	constexpr auto LOOK_INTERVAL = 50ms;

	// The signals that end the server are for the main thread, which knows the temporary files and the running program.
	std::thread startedWithoutSignals(const std::function<void()>& work) {
		sigset_t every;
		sigset_t before;
		::sigfillset(&every);
		::pthread_sigmask(SIG_SETMASK, &every, &before);
		std::thread thread(work);
		::pthread_sigmask(SIG_SETMASK, &before, nullptr);
		return thread;
	}

	Pids ownChildren() {
		return procTable::childrenByParent()[::getpid()];
	}

	// What an ended program left in the process group it led: a child whose own parent has ended is no longer under it.
	// While one of the group lives, no new process gets its number, so a process that has it stands for another group.
	void killGroupOf(pid_t ended) {
		if(::kill(ended, 0) != 0 && errno == ESRCH) ::kill(-ended, SIGKILL);
	}
}

clientRequests::clientRequests(std::function<void(const Json& ping)> answerPing) : answerPing(std::move(answerPing)) {
	reader = startedWithoutSignals([this]() { read(); });
}

// A reader that still waits for a line cannot be woken; the process ends with it.
clientRequests::~clientRequests() {
	std::unique_lock<std::mutex> lock(guard);
	const bool canJoin = hasEnded;
	lock.unlock();
	if(canJoin) {
		reader.join();
	} else {
		reader.detach();
	}
}

std::optional<clientMessage> clientRequests::next() {
	std::unique_lock<std::mutex> lock(guard);
	changed.wait(lock, [&]() { return !waiting.empty() || hasEnded; });
	if(waiting.empty()) return std::nullopt;
	clientMessage message = std::move(waiting.front());
	waiting.pop_front();
	running = std::as_const(message.request)["id"];
	runningSince = std::chrono::steady_clock::now();
	callCancel::reset();
	return message;
}

bool clientRequests::finish() {
	const std::lock_guard<std::mutex> lock(guard);
	running.reset();
	changed.notify_all();
	return !callCancel::isAsked();
}

void clientRequests::read() {
	const std::unique_ptr<byteStream> input = byteStream::ofInput();
	std::string line;
	while(input->nextLine(line)) {
		const std::size_t size = line.size();
		const std::string given = text::trim(line);
		if(!given.empty()) {
			for(clientMessage& message : clientMessage::allIn(given)) take(std::move(message));
		}
		if(size >= clientMessage::LARGE_LINE) std::string().swap(line);
	}
	const std::lock_guard<std::mutex> lock(guard);
	hasEnded = true;
	changed.notify_all();
}

void clientRequests::take(clientMessage message) {
	const Json& request = message.request;
	const std::string method = request["method"].text();
	if(method == "notifications/cancelled") {
		cancel(request["params"]["requestId"]);
		return;
	}
	if(!message.asksForReply()) return;
	if(method == "ping" && keepsWaiting()) {
		answerPing(request);
		return;
	}
	const std::lock_guard<std::mutex> lock(guard);
	waiting.push_back(std::move(message));
	changed.notify_all();
}

void clientRequests::cancel(const Json& id) {
	if(id.isNull()) return;
	std::unique_lock<std::mutex> lock(guard);
	std::erase_if(waiting, [&](const clientMessage& message) { return message.request["id"] == id; });
	if(running != id) return;
	callCancel::ask();
	stopRunning(id, lock);
}

// Each program the call runs is asked to end, then killed, until the call itself has ended. The next one may have
// started by the time a wait is over. None of its programs is signaled, as the lock is held from the look at the id on.
void clientRequests::stopRunning(const Json& id, std::unique_lock<std::mutex>& lock) {
	const auto killTime = std::chrono::steady_clock::now() + CLEANUP_TIME;
	Pids stopped;
	while(running == id) {
		const bool isTimeUp = std::chrono::steady_clock::now() >= killTime;
		for(const long long child : ownChildren()) {
			const bool isNew = !holdsPid(stopped, child);
			if(isNew) stopped.push_back(child);
			if(isTimeUp) {
				procTable::stopTree(static_cast<pid_t>(child));
			} else if(isNew) {
				procTable::signalTree(static_cast<pid_t>(child), SIGTERM);
			}
		}
		changed.wait_for(lock, LOOK_INTERVAL);
	}
	for(const long long child : stopped) killGroupOf(static_cast<pid_t>(child));
}

bool clientRequests::keepsWaiting() {
	std::unique_lock<std::mutex> lock(guard);
	const auto arrived = std::chrono::steady_clock::now();
	while(running || !waiting.empty()) {
		auto patienceEnd = arrived + PING_PATIENCE;
		if(running) patienceEnd = std::min(patienceEnd, runningSince + PING_PATIENCE);
		if(changed.wait_until(lock, patienceEnd) == std::cv_status::timeout) return true;
	}
	return false;
}
