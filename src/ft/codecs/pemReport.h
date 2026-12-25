#pragma once
#include <string>

// What the blocks of a PEM file are: a certificate with its names and dates, the kind and the size of a key, whose
// request one is. No part of a private key is ever shown.
class pemReport {
public:
	static bool isIn(const std::string& text);
	// how goes with the format into the verdict: "auto-detected". Answers the exit code.
	static int show(const std::string& text, const std::string& how);
};
