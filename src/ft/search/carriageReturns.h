#pragma once
#include "text.h"

#include <string>

class searchTargets;

// The \r of a line that ends in \r\n, which is no part of the line a pattern is matched with.
namespace carriageReturns {
	// Whether the undelimited pattern finds nothing without a \r, which no modifier changes.
	bool areSoughtBy(const std::string& pattern, const std::string& modifiers);
	// "a.txt ends its lines in \r\n, which ft keeps apart from the text, so a \r there is never found", naming the files
	// searched that do; '' when none does.
	std::string words(const searchTargets& targets);
	// The undelimited pattern with each \r\n in it as \n, for a text whose lines end in \n alone.
	std::string readAsNewlines(const std::string& pattern);
}
