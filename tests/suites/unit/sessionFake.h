#pragma once
#include "testCase.h"

#include <string>

// One run of ft inside a fake Claude session: a shell whose argv[0] is claude, in its own folder, so the session root,
// its directory and what it started are all the test's own. It starts a child, an orphan that names the session's
// folder, and two orphans that name folders whose paths only hold the session's.
struct fakeSession {
	int exit = -1;
	// ft's output, then its errors.
	std::string output;
	std::string root;
	std::string child;
	std::string orphan;
	Strings strangers;
	// Everything above, for the detail of a check.
	std::string report;

	// Its environment has FAKE_SESSION_MARK=yes, and the names of what it starts begin with the marker.
	static fakeSession running(testCase& test, const std::string& marker, const Strings& ftArguments);
};
