#pragma once
#include "orderedMap.h"

#include <string>
#include <string_view>
#include <vector>

// Which access-log field each capture group of a search landed in, line by line. A group meant for one field can
// take another on some lines: " (5\d\d) " takes the status on one line and the bytes on the next, and counts both
// (measured three times: 39 clients for 6, from 84 lines where 14 had a server error). The whole match of a pattern
// without a group counts as its group 0 when it is a number.
class capturedFields {
public:
	// Lines that are no access-log lines are passed over. groups are the match's as regex::find() gives them.
	void add(std::string_view line, const std::vector<std::string_view>& groups);
	// "group 2 landed in bytes on 70 lines and status on 14: ...", for the first group that landed in more than
	// one field; '' when each kept to one.
	std::string words() const;

private:
	// By group number, the lines on which it landed in each field.
	orderedMap<std::size_t, orderedMap<std::string, long long>> landed;
};

// The values a grep pattern's first capture group took, counted over every matching line (the first match
// on each), so a search with many matches answers "which values, how many each" before its page of lines.
class capturedTally {
public:
	// The page of lines a search shows below its tally, unless limit is given.
	static constexpr std::size_t PAGE = 20;

	void add(std::string_view line, const std::vector<std::string_view>& groups);
	// Whether the search gets the tally: it has many matching lines, and the group took something on one of them. The
	// group of ^#|^\s*(//|\*) only holds the alternation together.
	bool isTelling() const;
	// "group 1 over 395 matching lines: 200 ×300, 404 ×80, 500 ×15", the commonest first.
	std::string text() const;

private:
	static constexpr long long LEAST_MATCHES = 50;

	orderedMap<std::string, long long> counts;
	long long lineCount = 0;
	capturedFields fields;

	std::string allDistinctWords() const;
};
