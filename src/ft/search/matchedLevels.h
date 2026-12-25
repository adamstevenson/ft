#pragma once
#include "levelTally.h"

#include <string>
#include <string_view>

// The levels of the log entries a search matched. Measured: Sonnet 5 found all 14 lines that hold a code, 12 at ERROR
// and 2 at INFO, and gave the ERROR ones as 11.
class matchedLevels {
public:
	void add(std::string_view line);
	// "by level: 12 ERROR, 2 INFO", '' for entries of one level, for lines that are no log's, and for more than are read.
	std::string words() const;

private:
	// More matches than this are counted by the call, not by eye.
	static constexpr long long MOST_LINES = 1000;

	levelTally levels;
	long long lineCount = 0;
	// Whether every line so far is a log entry, and they are not too many.
	bool isCounting = true;
};
