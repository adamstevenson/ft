#pragma once
#include "clientMessage.h"
#include "json.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

// The client's requests, one at a time. A thread of its own reads them, so the server hears two things while a call
// runs: that the client takes a call back (notifications/cancelled), and a ping.
class clientRequests {
public:
	// answerPing replies to a ping, on the reading thread, when the running call keeps it waiting.
	explicit clientRequests(std::function<void(const Json& ping)> answerPing);
	~clientRequests();
	clientRequests(const clientRequests&) = delete;
	clientRequests& operator=(const clientRequests&) = delete;

	// Waits for the next message that asks for a reply; nothing once stdin has closed and all of them were given.
	std::optional<clientMessage> next();
	// The request given last is answered: whether the client still wants the reply.
	bool finish();

private:
	std::function<void(const Json&)> answerPing;
	std::mutex guard;
	std::condition_variable changed;
	std::deque<clientMessage> waiting;
	// The id of the request that is being answered.
	std::optional<Json> running;
	std::chrono::steady_clock::time_point runningSince;
	bool hasEnded = false;
	std::thread reader;

	void read();
	void take(clientMessage message);
	void cancel(const Json& id);
	void stopRunning(const Json& id, std::unique_lock<std::mutex>& lock);
	bool keepsWaiting();
};
