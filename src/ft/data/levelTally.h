#pragma once
#include "orderedMap.h"
#include "text.h"

#include <optional>
#include <string>
#include <string_view>

// How many entries of a log are at each level, the first line of the last entry at each with its line number, and
// the ERROR entries by root cause. An entry is a line that starts with a timestamp or level and every line after it
// that does not (a stack trace, a Caused by: chain), so a trace counts once.
class levelTally {
public:
	// number is the line's number in its file, or 0 where that is not known.
	void add(std::string_view line, long long number);
	// Ends the entry being read: another began, or no line is left.
	void closeEntry();

	long long total() const;
	// Whether the entries are at more than one level.
	bool isMixed() const { return levels.size() > 1; }
	// "5 ERROR, 8 WARN, 30 INFO"
	std::string countsText() const;
	// "5 ERROR (first line 5 at 2026-12-01T03:23:39Z, last line 37), 8 WARN, 30 INFO": where the worst level is.
	std::string countsWithWorstLinesText() const;
	// One "last ERROR (line 37): ERROR [E219] upstream reset" per level present, its timestamp left out.
	Strings lastLineTexts() const;
	// "ERROR entries by root cause: 3 java.net.SocketTimeoutException, 2 \"disk full\"", or '' when the lines
	// themselves show every cause: fewer than two ERROR entries, or none with a trace.
	std::string causesText();

private:
	inline static const Strings WORST_FIRST = {"PHP Fatal", "ERROR", "PHP Warning", "WARN"};

	struct levelCount {
		long long count = 0;
		long long firstNumber = 0;
		std::string firstTime;
		long long lastNumber = 0;
		std::string lastLine;
	};
	struct errorEntry {
		std::string message;
		// Its first exception line and its last Caused by: line.
		std::string exception;
		std::string causedBy;
		// Whether a header of a Python traceback stood in it.
		bool hasTraceback = false;
	};
	orderedMap<std::string, levelCount> levels;
	// The ERROR entry being read.
	std::optional<errorEntry> openError;
	orderedMap<std::string, long long> causes;
	// ERROR entries that carried a trace: without one, each line already says its cause.
	long long tracedErrors = 0;

	std::string worstLevel() const;
	void continueEntry(std::string_view line);
};
