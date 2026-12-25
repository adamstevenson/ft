#pragma once
#include "argParser.h"
#include "text.h"

#include <string>

// The note a pattern count over a CSV or TSV adds when lines of it hold a quoted field with the delimiter inside: a
// regex over the raw text splits that field at the delimiter and reads the wrong column on those lines, so the count
// is off with nothing to show it. ft_table parses the quotes.
class quotedFieldNote {
public:
	// One note, for the first of the paths that is a table with such lines; '' when none is.
	static std::string forStats(const Strings& paths, const flagValues& flags, const Strings& wanted);
	static std::string forTally(const Strings& paths, const flagValues& flags);
};
