#include "callCancel.h"

#include "fail.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>

namespace {
	std::atomic<bool> asked = false;
	std::mutex sleeping;
	std::condition_variable woken;
	// Past about 9.2e9 seconds the clock's nanoseconds overflow, and the wait would end at once.
	constexpr double LONGEST_SLEEP = 1e9;
}

void callCancel::reset() {
	asked = false;
}

void callCancel::ask() {
	const std::lock_guard<std::mutex> lock(sleeping);
	asked = true;
	woken.notify_all();
}

bool callCancel::isAsked() {
	return asked;
}

void callCancel::stopIfAsked() {
	if(asked) fail("the client took this call back, so the rest of it did not run");
}

void callCancel::sleep(double seconds) {
	std::unique_lock<std::mutex> lock(sleeping);
	woken.wait_for(lock, std::chrono::duration<double>(std::min(seconds, LONGEST_SLEEP)), isAsked);
}
