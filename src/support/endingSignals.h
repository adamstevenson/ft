#pragma once
#include <csignal>

// The signals a program is asked to end by: SIGTERM, SIGINT and SIGHUP.
namespace endingSignals {
	// Has the handler called for each. An ignored one, as under nohup, stays ignored, and one that has a handler keeps it.
	void catchWith(void (*handler)(int signal));
	// Each ends the process again; an ignored one stays ignored.
	void release();

	// While it lives they wait, as far as this thread is concerned.
	class held {
	public:
		held();
		~held();
		held(const held&) = delete;
		held& operator=(const held&) = delete;

	private:
		sigset_t before;
	};
}
