#pragma once
#include "testCase.h"

// ft with the test's folder as its base, the way ft-mcp passes one: every path is shown as seen from there, also when
// it was given as an absolute one.
namespace folderCalls {
	inline Strings basedOn(const std::string& base, const Strings& arguments) {
		Strings based = {"--relative-to", base};
		based.insert(based.end(), arguments.begin(), arguments.end());
		return based;
	}

	inline programAnswer ft(const testCase& test, const Strings& arguments, const programOptions& options = {}) {
		return test.ft(basedOn(test.folder(), arguments), options);
	}
}
