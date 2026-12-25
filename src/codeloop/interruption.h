#pragma once

// A signal that asks this program to end (Ctrl-C, SIGTERM or SIGHUP) is kept here until the run has come to a place
// where it can stop what it started and say what became of it.
namespace interruption {
	// From here on. False when it cannot be set up, the reason in files::lastProblem().
	bool watch();
	// The signal that came, 0 for none.
	int signal();
	// A descriptor that can be read once one has come, to be waited for beside others.
	int descriptor();
}
