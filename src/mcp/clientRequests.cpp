#include "clientRequests.h"

#include "byteStream.h"
#include "endingSignals.h"
#include "fail.h"
#include "jsonRpc.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace {
	using namespace std::chrono_literals;

	// More calls than that wait for a worker in their order.
	constexpr std::size_t MOST_WORKERS = 64;
	// Tests and builds use several processors each, and other sessions have servers of their own.
	constexpr std::size_t PROCESSORS_PER_PROGRAM = 4;
	constexpr std::size_t FEWEST_PROGRAMS = 4;
	// The other workers are left for calls that run none.
	constexpr std::size_t MOST_PROGRAMS = MOST_WORKERS / 2;
	// How often what a call started since the last look is stopped too.
	constexpr auto LOOK_INTERVAL = 50ms;

	std::size_t mostPrograms() {
		const std::size_t share = std::thread::hardware_concurrency() / PROCESSORS_PER_PROGRAM;
		return std::clamp(share, FEWEST_PROGRAMS, MOST_PROGRAMS);
	}

	// It blocks every signal: those that end the server are for the thread that serves.
	std::thread startedWithoutSignals(const std::function<void()>& work) {
		const endingSignals::allHeld untilStarted;
		return std::thread(work);
	}
}

clientRequests::clientRequests(callOrder order, answering answers)
	: order(std::move(order)), answers(std::move(answers)) {}

clientRequests::~clientRequests() {
	std::unique_lock<std::mutex> lock(guard);
	finished.wait(lock, [this]() { return calls.empty(); });
	isClosing = true;
	handedOut.notify_all();
	takenBack.notify_all();
	lock.unlock();
	for(std::thread& worker : workers) worker.join();
	if(stopper.joinable()) stopper.join();
}

void clientRequests::serve() {
	stopper = startedWithoutSignals([this]() { stopTakenBack(); });
	std::unique_lock<std::mutex> lock(guard);
	if(!addWorker()) fail("the system allows no thread to answer calls");
	lock.unlock();
	const std::unique_ptr<byteStream> input = byteStream::ofInput();
	std::string line;
	while(input->nextLine(line)) {
		const bool isLarge = line.size() >= clientMessage::LARGE_LINE;
		const std::string given = text::trim(line);
		if(!given.empty()) {
			for(clientMessage& message : clientMessage::allIn(given)) take(std::move(message));
		}
		if(isLarge) {
			std::string().swap(line);
			answers.releaseMemory();
		}
	}
}

void clientRequests::take(clientMessage message) {
	const Json& request = message.request;
	const std::string method = request["method"].text();
	if(method == "notifications/cancelled") {
		cancel(request["params"]["requestId"]);
	} else if(!message.failure.isNull()) {
		answers.send(message.failure);
	} else if(message.asksForReply() && method == "tools/call") {
		add(std::move(message));
	} else if(message.asksForReply()) {
		answers.send(answers.reply(request));
	}
}

void clientRequests::add(clientMessage message) {
	const Call call = std::make_shared<givenCall>();
	call->request = std::move(message.request);
	call->isLarge = message.isLarge;
	call->reach = order.reachOf(std::as_const(call->request)["params"]);
	const std::lock_guard<std::mutex> lock(guard);
	for(const Call& earlier : calls) call->reach = callOrder::reachBeside(call->reach, earlier->reach);
	for(const Call& earlier : calls) {
		if(callOrder::hasToWait(call->reach, earlier->reach)) call->awaited.insert(earlier.get());
	}
	calls.push_back(call);
	if(!call->awaited.empty()) return;
	ready.push_back(call);
	handOut();
}

// One that has not started never does. The programs of one that runs are stopped by a thread of its own, as that may
// take seconds.
void clientRequests::cancel(const Json& id) {
	if(id.isNull()) return;
	const std::lock_guard<std::mutex> lock(guard);
	const std::vector<Call> given = calls;
	for(const Call& call : given) {
		if(std::as_const(call->request)["id"] != id) continue;
		callCancel::ask(call->state);
		if(!call->isStarted) remove(call);
	}
	takenBack.notify_all();
}

// False where the system allows no more threads.
bool clientRequests::addWorker() {
	const std::optional<ftError> failure = failureOf([this]() {
		workers.push_back(startedWithoutSignals([this]() { work(); }));
	});
	if(failure) return false;
	idleWorkers++;
	return true;
}

// Sees to a worker for each call that can start. With too few, those there are take one after the other.
void clientRequests::handOut() {
	while(idleWorkers < ready.size() && workers.size() < MOST_WORKERS) {
		if(!addWorker()) break;
	}
	handedOut.notify_all();
}

// The calls that waited for it alone can start.
void clientRequests::remove(const Call& call) {
	const givenCall* const gone = call.get();
	std::erase_if(ready, [gone](const Call& other) { return other.get() == gone; });
	std::erase_if(calls, [gone](const Call& other) { return other.get() == gone; });
	for(const Call& other : calls) {
		if(other->awaited.erase(gone) > 0 && other->awaited.empty()) ready.push_back(other);
	}
	handOut();
	finished.notify_all();
}

void clientRequests::work() {
	while(Call call = next()) {
		answer(*call);
		finish(std::move(call));
	}
}

std::deque<clientRequests::Call>::iterator clientRequests::firstStartable() {
	const bool hasRoom = programCalls < mostPrograms();
	return std::ranges::find_if(ready, [hasRoom](const Call& call) { return hasRoom || !call->reach.mayRunPrograms; });
}

clientRequests::Call clientRequests::next() {
	std::unique_lock<std::mutex> lock(guard);
	handedOut.wait(lock, [this]() { return firstStartable() != ready.end() || isClosing; });
	const auto chosen = firstStartable();
	if(chosen == ready.end()) return nullptr;
	Call call = std::move(*chosen);
	ready.erase(chosen);
	call->isStarted = true;
	if(call->reach.mayRunPrograms) programCalls++;
	idleWorkers--;
	return call;
}

// The reply goes out before the calls that wait for this one start, so theirs come after it.
void clientRequests::answer(givenCall& call) {
	callCancel::reset(&call.state);
	const Json& request = call.request;
	const std::optional<ftError> failure = failureOf([&]() {
		const Json reply = answers.reply(request);
		if(!callCancel::isAsked()) answers.send(reply);
	});
	if(failure && !callCancel::isAsked()) {
		const Json refusal = jsonRpc::error(request["id"], jsonRpc::INTERNAL_ERROR, failure->message);
		const std::optional<ftError> unsent = failureOf([&]() { answers.send(refusal); });
		if(unsent) console::err("ft-mcp: a call got no reply: " + unsent->message + "\n");
	}
	callCancel::reset(nullptr);
}

void clientRequests::finish(Call call) {
	std::unique_lock<std::mutex> lock(guard);
	Json request = std::exchange(call->request, Json());
	const bool releases = call->isLarge || wasLarge;
	wasLarge = call->isLarge;
	lock.unlock();
	// Its arguments go before the memory is given back.
	request = Json();
	if(releases) answers.releaseMemory();
	lock.lock();
	idleWorkers++;
	if(call->reach.mayRunPrograms) programCalls--;
	remove(call);
}

std::vector<clientRequests::Call> clientRequests::callsToStop() const {
	std::vector<Call> stopped;
	for(const Call& call : calls) {
		if(call->state.isTakenBack()) stopped.push_back(call);
	}
	return stopped;
}

void clientRequests::stopTakenBack() {
	std::unique_lock<std::mutex> lock(guard);
	while(!isClosing) {
		const std::vector<Call> stopped = callsToStop();
		if(stopped.empty()) {
			takenBack.wait(lock);
			continue;
		}
		lock.unlock();
		for(const Call& call : stopped) call->state.stopPrograms();
		lock.lock();
		takenBack.wait_for(lock, LOOK_INTERVAL);
	}
}
