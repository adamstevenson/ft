#include "interruption.h"

#include "endingSignals.h"
#include "files.h"
#include "process.h"

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <unistd.h>

namespace {
	int wakingEnds[2] = {-1, -1};
	volatile std::sig_atomic_t caught = 0;

	void keep(int signal) {
		const int problem = errno;
		caught = signal;
		// A pipe that is full has woken the reader already.
		[[maybe_unused]] const ssize_t written = ::write(wakingEnds[1], "", 1);
		errno = problem;
	}
}

bool interruption::watch() {
	if(::pipe(wakingEnds) != 0) {
		files::setSystemProblem();
		return false;
	}
	for(const int end : wakingEnds) {
		process::keepToSelf(end);
		if(::fcntl(end, F_SETFL, O_NONBLOCK) == 0) continue;
		files::setSystemProblem();
		return false;
	}
	endingSignals::catchWith(keep);
	return true;
}

int interruption::signal() {
	return caught;
}

int interruption::descriptor() {
	return wakingEnds[0];
}
