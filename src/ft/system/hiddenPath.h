#pragma once
#include <string>

// A path that may exist though this user cannot look at it, as when a folder above it is closed.
class hiddenPath {
public:
	// Why it cannot be told whether the path exists; '' when it can.
	static std::string because(const std::string& path);
};
