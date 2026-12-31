#pragma once
#include <csignal>

// The signals a program is asked to end by: SIGTERM, SIGINT and SIGHUP.
namespace endingSignals {
	// Has the handler called for each. An ignored one, as under nohup, stays ignored, and one that has a handler keeps it.
	void catchWith(void (*handler)(int signal));
	// Each ends the process again; an ignored one stays ignored.
	void release();

	// Ends this process by the signal, whether this thread blocks it, catches it or ignores it. A handler may call it.
	[[noreturn]] void endBy(int signal);
	// For a thread that is not to go on while another ends the process.
	[[noreturn]] void awaitEnd();

	// While it lives they wait, as far as this thread is concerned.
	class held {
	public:
		held();
		~held();
		held(const held&) = delete;
		held& operator=(const held&) = delete;

	protected:
		explicit held(const sigset_t& signals);

	private:
		sigset_t before;
	};

	// The same for every signal there is. A thread or a copy of this process that is made meanwhile has them blocked.
	class allHeld : public held {
	public:
		allHeld();
	};

	// This thread blocks no signal from here on.
	void holdNone();
}
