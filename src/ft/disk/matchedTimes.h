#pragma once
#include "text.h"

#include <string>

class lineFilter;

// The matching lines of a search whose times are written in several zones (one per service, as logs copied off
// different hosts are): which came first in real time, and how far apart the first and last are, worked out in UTC.
// Read by eye, the stamps are compared as written.
class matchedTimes {
public:
	// "; the matching lines' times are in 3 zones (Z, -05:00, +0100): in UTC the earliest is a.log:39 at ... and the
	// latest b.log:12 at ..., 2100 ms apart", '' when they are in one zone, or too many to read again. The patterns
	// have their delimiters, and only the lines the filter keeps count.
	static std::string verdictWords(const Strings& paths, const Strings& patterns, const lineFilter& filter);
};
