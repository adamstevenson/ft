#pragma once
#include <string>

// A JSON Web Token read, never trusted: its header and claims, its times in words, and its signature unchecked.
class jwtReport {
public:
	static bool isIn(const std::string& text);
	// how goes with the format into the verdict: "auto-detected". Answers the exit code.
	static int show(const std::string& token, const std::string& how);
};
