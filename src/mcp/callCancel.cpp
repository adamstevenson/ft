#include "callCancel.h"

#include "fail.h"
#include "procTable.h"
#include "wallClock.h"

#include <algorithm>
#include <csignal>

namespace {
	using namespace std::chrono_literals;

	// How long a program that is asked to end may take before it is killed. One of ft's own needs a few milliseconds to
	// remove its files, but a busy machine may give it no processor for a second and more.
	constexpr auto CLEANUP_TIME = 5s;
	// Past about 9.2e9 seconds the clock's nanoseconds overflow, and the wait would end at once.
	constexpr double LONGEST_SLEEP = 1e9;

	thread_local callCancel::state* ownCall = nullptr;
}

callCancel::state::state() : children{.started = [this](pid_t pid) { addProgram(pid); },
	.ended = [this](pid_t pid) { removeProgram(pid); }} {}

void callCancel::state::takeBack() {
	const std::lock_guard<std::mutex> lock(guard);
	if(asked) return;
	killTime = std::chrono::steady_clock::now() + CLEANUP_TIME;
	asked = true;
	woken.notify_all();
}

void callCancel::state::stopPrograms() {
	const std::lock_guard<std::mutex> lock(guard);
	const bool isTimeUp = std::chrono::steady_clock::now() >= killTime;
	for(program& child : running) {
		if(isTimeUp) {
			procTable::stopTree(child.pid);
		} else if(!child.isAskedToEnd) {
			procTable::signalTree(child.pid, SIGTERM);
		}
		child.isAskedToEnd = true;
	}
}

void callCancel::state::sleep(double seconds) {
	std::unique_lock<std::mutex> lock(guard);
	woken.wait_for(lock, std::chrono::duration<double>(std::min(seconds, LONGEST_SLEEP)), [this]() { return isTakenBack(); });
}

void callCancel::state::addProgram(pid_t pid) {
	const std::lock_guard<std::mutex> lock(guard);
	running.push_back({pid, false});
}

// What an ended program left in the process group it led: a child whose own parent has ended is no longer under it.
// The program is not collected yet, so its pid stands for no other group.
void callCancel::state::removeProgram(pid_t pid) {
	const std::lock_guard<std::mutex> lock(guard);
	std::erase_if(running, [&](const program& child) { return child.pid == pid; });
	if(asked) ::kill(-pid, SIGKILL);
}

void callCancel::reset(state* call) {
	ownCall = call;
	if(call == nullptr) {
		process::watchChildren(nullptr);
	} else {
		process::watchChildren(&call->watcher());
	}
}

void callCancel::ask(state& call) {
	call.takeBack();
}

bool callCancel::isAsked() {
	return ownCall != nullptr && ownCall->isTakenBack();
}

void callCancel::stopIfAsked() {
	if(isAsked()) fail("the client took this call back, so the rest of it did not run");
}

void callCancel::sleep(double seconds) {
	if(ownCall == nullptr) {
		wallClock::sleep(seconds);
	} else {
		ownCall->sleep(seconds);
	}
}
