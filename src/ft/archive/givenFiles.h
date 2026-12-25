#pragma once
#include "text.h"

class caseMisses;
class excludeList;

// Paths as a command was given them, a glob that names no file expanded the way a shell would.
class givenFiles {
public:
	// Keeps in misses the files each glob passed over only for their letter case.
	static Strings expandInto(const Strings& given, caseMisses& misses);
	// The same, less what the list keeps out of each glob. A path given by name stays.
	static Strings expandInto(const Strings& given, caseMisses& misses, excludeList& excluded);
	// The same, a path that leads to nothing refused.
	static Strings existing(const Strings& given, caseMisses& misses);
	static Strings existing(const Strings& given, caseMisses& misses, excludeList& excluded);
};
