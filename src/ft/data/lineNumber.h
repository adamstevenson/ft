#pragma once
#include "writtenNumber.h"

#include <string>
#include <string_view>

// The number stats takes from a line: what a pattern given for it matches, else the line itself when it is one, else
// the first number in it.
class lineNumber {
public:
	// takesCommas is for lines that are no delimited text, where 1,200 is one number and not two fields.
	static lineNumber first(bool takesCommas);
	// The pattern has its delimiters.
	static lineNumber matching(const std::string& pattern);

	enum class outcome {
		NUMBER, NO_MATCH,
		// The pattern matched something else.
		NOT_A_NUMBER,
		// PCRE gave up on the line.
		UNCHECKED
	};

	struct reading {
		outcome result = outcome::NO_MATCH;
		// As the line has it, and what it says.
		std::string_view written;
		writtenNumber::reading number;
		// The unit of size that directly follows it and is not applied, as the G of 2G; '' for none.
		std::string_view unit = {};
	};

	reading in(std::string_view line) const;
	const std::string& pattern() const { return delimited; }

private:
	std::string delimited;
	bool readsWholeLines;

	// False for the caller's own pattern, which takes just the part of a number that is wanted.
	bool looksForUnits;

	lineNumber(const std::string& pattern, bool readsWholeLines, bool looksForUnits)
		: delimited(pattern), readsWholeLines(readsWholeLines), looksForUnits(looksForUnits) {}
};
