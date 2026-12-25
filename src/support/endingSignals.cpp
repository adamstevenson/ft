#include "endingSignals.h"

namespace {
	constexpr int SIGNALS[] = {SIGTERM, SIGINT, SIGHUP};

	sigset_t setOfAll() {
		sigset_t signals;
		sigemptyset(&signals);
		for(const int signal : SIGNALS) sigaddset(&signals, signal);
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

endingSignals::held::held() {
	const sigset_t signals = setOfAll();
	::pthread_sigmask(SIG_BLOCK, &signals, &before);
}

endingSignals::held::~held() {
	::pthread_sigmask(SIG_SETMASK, &before, nullptr);
}
