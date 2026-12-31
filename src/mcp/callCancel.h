#pragma once
#include "process.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <sys/types.h>
#include <vector>

// Whether the client has taken back a call that is being answered. What the call has running then is stopped from
// another thread; the call itself asks here before it starts anything more. Each call is answered by one thread, and
// but for ask() these speak of the call of the thread that asks.
namespace callCancel {
	// What is known of one call. It has to last until its thread was given another or none.
	class state {
	public:
		state();
		state(const state&) = delete;
		state& operator=(const state&) = delete;

		void takeBack();
		bool isTakenBack() const { return asked; }
		// Of a call taken back: asks each program it runs to end, once, and kills those left when their time is up. The
		// next one may start at any time, so this is called again until the call has ended.
		void stopPrograms();
		// Ends early when the call is taken back.
		void sleep(double seconds);
		const process::childWatcher& watcher() const { return children; }

	private:
		struct program {
			pid_t pid;
			bool isAskedToEnd;
		};

		// Held while a program is signaled, so none is collected meanwhile and no pid is that of another process.
		std::mutex guard;
		std::condition_variable woken;
		std::atomic<bool> asked = false;
		std::chrono::steady_clock::time_point killTime;
		std::vector<program> running;
		process::childWatcher children;

		void addProgram(pid_t pid);
		void removeProgram(pid_t pid);
	};

	// The thread goes on with this call, or with none.
	void reset(state* call);
	// Takes a call back, from any thread.
	void ask(state& call);
	// False on a thread without a call.
	bool isAsked();
	// Fails the call when it was taken back.
	void stopIfAsked();
	// Ends early when the call is taken back.
	void sleep(double seconds);
}
