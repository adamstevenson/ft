#pragma once
#include "text.h"

#include <string>
#include <string_view>
#include <vector>

// A compact map of a file's indentation regions (and line endings when the file mixes them), so the tab/space/CRLF
// facts an anchor needs are visible without a cat -A. Runs of column-0 and blank lines are absorbed into the
// surrounding style, so a normal file collapses to one region and an anomaly — spaces inside a tab file, a stray CRLF
// block — stands out as its own range.
class whitespaceMap {
public:
	void addLinesOf(std::string_view text);
	// The map of the lines that come right after these.
	void append(const whitespaceMap& later);

	long long lineCount() const { return lines; }
	// "LF", "CRLF" or "MIXED".
	std::string endings() const;
	// "L1-9 tabs · L10-12 spaces", '' for a file with no indented line.
	std::string regionsText() const;

private:
	enum class ending { NONE, LF, CRLF };

	struct region {
		long long first;
		long long last;
		std::string_view style;
		// Of its first line.
		ending lineEnding;

		bool continuesAs(const region& next) const { return style == next.style && lineEnding == next.lineEnding; }
	};

	// As many as are shown and one more, which tells that there are more.
	std::vector<region> regions;
	long long lines = 0;
	bool hasLf = false;
	bool hasCrlf = false;

	void add(std::string_view line, ending lineEnding);
	void add(const region& next);
	static std::string endingName(ending lineEnding);
};
