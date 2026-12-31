#include "endingSignals.h"

#include <poll.h>
#include <unistd.h>

namespace {
	constexpr int SIGNALS[] = {SIGTERM, SIGINT, SIGHUP};

	sigset_t setOfAll() {
		sigset_t signals;
		sigemptyset(&signals);
		for(const int signal : SIGNALS) sigaddset(&signals, signal);
		return signals;
	}

	sigset_t setOfEverySignal() {
		sigset_t signals;
		sigfillset(&signals);
		return signals;
	}

	auto handlerOf(int signal) {
		struct sigaction current = {};
		::sigaction(signal, nullptr, &current);
		return current.sa_handler;
	}
}

void endingSignals::catchWith(void (*handler)(int signal)) {
	struct sigaction caught = {};
	caught.sa_handler = handler;
	caught.sa_mask = setOfAll();
	caught.sa_flags = SA_RESTART;
	for(const int signal : SIGNALS) {
		if(handlerOf(signal) == SIG_DFL) ::sigaction(signal, &caught, nullptr);
	}
}

void endingSignals::release() {
	for(const int signal : SIGNALS) {
		if(handlerOf(signal) != SIG_IGN) std::signal(signal, SIG_DFL);
	}
}

void endingSignals::endBy(int signal) {
	std::signal(signal, SIG_DFL);
	sigset_t own;
	sigemptyset(&own);
	sigaddset(&own, signal);
	::pthread_sigmask(SIG_UNBLOCK, &own, nullptr);
	::raise(signal);
	// The first process of a container is spared by the signals it raises.
	::_exit(128 + signal);
}

void endingSignals::awaitEnd() {
	while(true) ::poll(nullptr, 0, -1);
}

void endingSignals::holdNone() {
	sigset_t none;
	sigemptyset(&none);
	::pthread_sigmask(SIG_SETMASK, &none, nullptr);
}

endingSignals::held::held() : held(setOfAll()) {}

endingSignals::held::held(const sigset_t& signals) {
	::pthread_sigmask(SIG_BLOCK, &signals, &before);
}

endingSignals::allHeld::allHeld() : held(setOfEverySignal()) {}

endingSignals::held::~held() {
	::pthread_sigmask(SIG_SETMASK, &before, nullptr);
}
