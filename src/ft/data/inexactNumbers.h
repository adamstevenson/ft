#pragma once
#include "text.h"

#include <string>

// The numbers of a JSON text that reading it may not keep: more digits than a double holds, or beyond its range. Two
// texts whose values read alike hold the same data only when these are the same too.
class inexactNumbers {
public:
	// Sorted, so a reordering of keys changes none.
	static Strings in(const std::string& json);
};
