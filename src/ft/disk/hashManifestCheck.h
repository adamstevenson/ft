#pragma once
#include <string>

// ft hash --check, as sha256sum -c: each line of a manifest names a file and the digest it should
// have, and gets one row: OK, FAILED (other bytes, or unreadable) or MISSING.
class hashManifestCheck {
public:
	// The exit code.
	static int report(const std::string& manifest);
};
