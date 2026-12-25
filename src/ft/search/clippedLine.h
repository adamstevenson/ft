#pragma once
#include <string>
#include <string_view>

// A line as a search shows it: a match and the bytes near it, so a hit inside a minified bundle costs a window
// instead of the whole 500KB line; an elided stretch prints as "…". Clipping costs the line its use as an anchor, so
// it has to buy something: a line that would shed less than one window prints whole. A clip of 0 keeps every line
// whole.
struct clippedLine {
	std::string text;
	// How many bytes the line lost.
	long long removed = 0;

	// Keeps each match of the delimited pattern and clip bytes either side of it.
	static clippedLine aroundMatches(std::string_view line, const std::string& pattern, long long clip);
	// The same for one match, given by where it starts and ends in the line.
	static clippedLine aroundSpan(std::string_view line, std::size_t start, std::size_t end, long long clip);
	// A line beside a match has none to centre on, so it keeps its first bytes, as many as a match's window spends.
	static clippedLine besideMatch(std::string_view line, long long clip);

	// "  [clipped 498KB]", '' for a whole line.
	std::string mark() const;
};
