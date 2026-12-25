#include "leftovers.h"

#include "procTable.h"

#include <csignal>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

namespace {
	constexpr int LOOK_MILLISECONDS = 5;
	// A process the system holds up, as on a dead network drive, is not waited for longer.
	constexpr int MOST_LOOKS = 1000;

	void takeEnded() {
		while(::waitpid(-1, nullptr, WNOHANG) > 0) continue;
	}
}

leftovers::leftovers() {
#ifdef __linux__
	::prctl(PR_SET_CHILD_SUBREAPER, 1);
#endif
}

// Killed until none is left, as one may start another meanwhile.
leftovers::~leftovers() {
	const pid_t self = ::getpid();
	for(int look = 0; look < MOST_LOOKS; look++) {
		takeEnded();
		const Pids pids = procTable::treeOf(self);
		if(pids.size() < 2) return;
		for(const long long pid : pids) {
			if(pid != self) ::kill(static_cast<pid_t>(pid), SIGKILL);
		}
		::poll(nullptr, 0, LOOK_MILLISECONDS);
	}
}
