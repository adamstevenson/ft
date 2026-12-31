#pragma once
#include "callCancel.h"
#include "callOrder.h"
#include "clientMessage.h"
#include "json.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

// The client's requests. The thread that serves them reads and never waits for an answer: tool calls run side by side
// on threads of their own, but for those that callOrder makes wait, and all else is answered at once. So while calls
// run the server hears that the client takes one back (notifications/cancelled), and a ping. Only so many calls that
// may run programs do so at once, as the machine has to carry them; the others go past those that wait.
class clientRequests {
public:
	// Several threads may call each of these at once.
	struct answering {
		std::function<Json(const Json& request)> reply;
		std::function<void(const Json& reply)> send;
		// Called when a large message is done with.
		std::function<void()> releaseMemory;
	};

	clientRequests(callOrder order, answering answers);
	// Every call that was read is finished and answered first.
	~clientRequests();
	clientRequests(const clientRequests&) = delete;
	clientRequests& operator=(const clientRequests&) = delete;

	// Until stdin closes.
	void serve();

private:
	struct givenCall {
		Json request;
		bool isLarge = false;
		callOrder::reach reach;
		callCancel::state state;
		// The calls before it that it waits for.
		std::set<const givenCall*> awaited;
		bool isStarted = false;
	};
	using Call = std::shared_ptr<givenCall>;

	callOrder order;
	answering answers;
	// Guards all below. Never held while a call is answered or a program is signaled.
	std::mutex guard;
	// Something for a worker to do, for the stopper, and for whoever waits for the last call.
	std::condition_variable handedOut;
	std::condition_variable takenBack;
	std::condition_variable finished;
	// Those not finished, in the order they were sent, and those of them that a worker can start.
	std::vector<Call> calls;
	std::deque<Call> ready;
	// A thread that started a program has to outlive it, so each stays until the end.
	std::vector<std::thread> workers;
	std::size_t idleWorkers = 0;
	// Calls being answered that may run programs.
	std::size_t programCalls = 0;
	std::thread stopper;
	bool isClosing = false;
	// The advisors hold a call's arguments until the next call.
	bool wasLarge = false;

	void take(clientMessage message);
	void add(clientMessage message);
	void cancel(const Json& id);

	// These need the guard.
	bool addWorker();
	void handOut();
	void remove(const Call& call);
	// The first of those ready that there is room for, or their end.
	std::deque<Call>::iterator firstStartable();
	std::vector<Call> callsToStop() const;

	void work();
	// Waits for a call to answer; none once the server ends.
	Call next();
	void answer(givenCall& call);
	void finish(Call call);
	void stopTakenBack();
};
