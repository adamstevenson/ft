#pragma once
#include "text.h"

#include <string>

// The addresses programs on this machine get for a name. getent asks the C library, so /etc/hosts and nsswitch
// play their part, as they do for curl, PHP and a browser, and dig's do not.
class systemResolver {
public:
	struct lookedUp {
		// Each once, in the order getent gave them.
		Strings addresses;
		long long milliseconds = 0;
	};

	static lookedUp lookup(const std::string& name);
};

// What /etc/hosts says about a name, read from the file itself.
class hostsFile {
public:
	static Strings addresses(const std::string& name);
};
