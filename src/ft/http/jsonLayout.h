#pragma once
#include "clippedText.h"
#include "json.h"

#include <string>

// JSON laid out to be read in few lines: a value whose compact form fits in WIDTH columns where it stands
// stays on one line, so an array of records reads a record to a line; a larger object or array puts each
// member on a line of its own, indented. The marked numbers of exactNumbers are numbers again.
class jsonLayout {
public:
	static constexpr std::size_t WIDTH = 200;
	// An array on one line longer than this states its length after it; one split over lines always does.
	static constexpr std::size_t UNCOUNTED_ITEMS = 3;

	// The first bytes of the layout up to the limit, and how many come after them.
	static clippedText of(const Json& value, std::size_t limit);
};
