#pragma once
#include "text.h"

#include <optional>
#include <string>
#include <vector>

struct testFailure {
	std::string name;
	// Its message, trimmed, without blank lines.
	Strings detail;
};

// The counts and failures a test run printed.
struct testTally {
	long long passed = 0;
	// Those that failed, and those a plan announced that did not run.
	long long failed = 0;
	long long skipped = 0;
	// Each once, though a runner may print it twice.
	std::vector<testFailure> failures = {};
	// Where none failed, a line that tells of failures all the same, '' for none.
	std::string uncounted = "";

	// Of PHPUnit, jest, vitest, mocha, node --test and TAP, or of plain "N passed, N failed" when the output holds a
	// summary of none of those; nothing when they hold none at all. Several runs in one output are added up.
	static std::optional<testTally> of(const Strings& printed);
};
