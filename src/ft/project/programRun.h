#pragma once
#include "text.h"

#include <string>

// Runs a program from an argument list, never through a shell, and keeps what it printed: capture for a short
// program (getent, dig, sudo), watched for a long run such as a test suite.
class programRun {
public:
	struct captured {
		int exit = -1;
		std::string output;
		std::string errors;
		bool timedOut = false;
	};

	struct watchedRun {
		int exit = -1;
		// stdout and stderr, interleaved as printed.
		std::string output;
		double seconds = 0;
		bool timedOut = false;
		double timeout = 0;
	};

	// Run in the folder, '' for the current one. With seconds above 0 it is stopped, children and all, once
	// they pass.
	static captured capture(const Strings& command, const std::string& folder = "", double seconds = 0);
	// Stopped with every process it started once timeout seconds pass. The environment ("NAME=value" each) joins
	// the inherited one.
	static watchedRun watched(const Strings& command, const std::string& folder, double timeout,
		const Strings& environment);
};
