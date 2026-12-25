#pragma once
#include <string>

// Why the last call of OpenSSL failed.
class opensslReason {
public:
	// "wrong version number", "TLS alert 200" for an alert OpenSSL has no words for, or the system's own reason.
	static std::string of(unsigned long problem);
};
