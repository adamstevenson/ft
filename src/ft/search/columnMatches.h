#pragma once
#include "text.h"

#include <string>

class lineFilter;
class lineMatcher;

// The columns of a CSV or TSV file with a header row that a search's matches fell in. Measured: a grep for a status
// also matched the same word in a free-text column, and the count of matching lines was given as the count of rows
// with that status.
class columnMatches {
public:
	// "; legacy/names.csv has a header row; the matches fall in columns name (9), city (2); ..." for each of the first
	// files that is a CSV or TSV, for the verdict line: a line count over a table answered a question about one column
	// (11 lines hold é, 9 names do). Only the lines the filter keeps count. bares: the patterns as given, for the
	// ft_table call it names.
	static std::string verdictWords(const Strings& paths, const lineMatcher& matcher, const lineFilter& filter,
		const Strings& bares);
};
