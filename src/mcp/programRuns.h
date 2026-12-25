#pragma once
#include "ftResult.h"
#include "json.h"
#include "text.h"

#include <string>

// How often the session has run each program with the same arguments. A program that keeps state between runs (a retry
// counter, a queue it drains) answers differently each time, and a question about "the third attempt" counts every run
// of it. The number stands on the run's own status line. Measured: in a note after a pipe's last step it was read past,
// and the attempts were counted from the pipe's own steps.
class programRuns {
public:
	struct run {
		// What makes two runs the same program: its real path, or its name with the folder it runs in.
		std::string program;
		// The program and its arguments as the call names them.
		Strings words;
	};

	// Counts the run, whose status line the result's verdict is, and from the second one on adds its number there, with
	// how the earlier ones ended when one of them failed. Measured: with the number alone, the error of a first run made
	// by an earlier call was left out. A run given stdin is counted without a number, since a filter such as jq that
	// reads other input is no rerun.
	static void number(ftResult& result, const run& run, const Json& arguments);
};
