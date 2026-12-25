#pragma once
#include <string>

// A search whose every match is a declaration: a list of where things start, which says nothing of where they end.
// Measured: Haiku 5.5 took the function with the most lines up to the next def for the longest, blank lines and
// comments between the two included.
class declaredMatches {
public:
	// The note naming the ft_outline call that shows each one's lines, '' when any of the matches is something else.
	// The pattern is delimited; matchCount is how many lines of the file it matches.
	static std::string note(const std::string& path, const std::string& pattern, long long matchCount);
};
