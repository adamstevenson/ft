#pragma once
#include "text.h"

#include <string>

// The addresses programs on this machine get for a name. getent asks the C library, so /etc/hosts and nsswitch
// play their part, as they do for curl, PHP and a browser, and dig's do not.
class systemResolver {
public:
	// The C library waits 5 seconds for a name server before it asks the next one, so one that is dead leaves time.
	static constexpr int LONGEST_SECONDS = 15;

	struct lookedUp {
		// Each once, in the order getent gave them.
		Strings addresses;
		long long milliseconds = 0;
		// Stopped before it had answered, which does not say that the name has no address.
		bool timedOut = false;
	};

	static lookedUp lookup(const std::string& name);
};

// What /etc/hosts says about a name, read from the file itself.
class hostsFile {
public:
	static Strings addresses(const std::string& name);
};
