#pragma once
#include "lineHint.h"

#include <string>
#include <string_view>
#include <vector>

// Where an anchor stops matching the file: the longest run of its lines found together in the file, then the first
// line after that run beside the file's line, with the whitespace spelled out when only the whitespace differs.
// When the rest of the anchor sits further down the file, the anchor joined two places that are apart, and the
// words say so: offering the line in between as a substitute moves the edit.
class anchorAlignment {
public:
	// '' when no anchor line is in the file, when the first line that differs has no run of matching lines before
	// it, or when the file is too large to be one an anchor is copied from.
	static std::string explain(const std::string& content, const std::string& search);
	// The same of the lines at a hint or beside it, in the numbers the caller counts by; '' when none is like the
	// anchor's first line. Measured: told only where the whole anchor stood next, Haiku 4.5 took that place for the one
	// it had named rightly.
	static std::string explainAt(const std::string& content, const std::string& search, const lineHint& hint);

private:
	// A text's lines as they are, and less their outer blanks with each inner run of blanks, Unicode's too, made one
	// space.
	struct lineList {
		explicit lineList(const std::string& text);

		std::size_t size() const { return exact.size(); }

		std::vector<std::string_view> exact;
		std::vector<std::string> loose;
	};

	lineList anchor;
	lineList file;
	// Where the longest run starts in the file, and how many lines of it match as they are and loosely.
	std::size_t start = 0;
	std::size_t exactRun = 0;
	std::size_t looseRun = 0;
	// What the caller's line numbers have over those of this text.
	long long shift = 0;
	// How many lines the search for the run has laid beside the file's.
	std::size_t compared = 0;

	anchorAlignment(const std::string& content, const std::string& search);
	void findLongestRun();
	void considerRun(std::size_t fileStart);
	std::string reportAt(long long line);
	std::string fileLine(const std::string& prefix, std::size_t index) const;
	std::size_t runFrom(std::size_t fileStart, bool isExact) const;
	bool lineMatches(std::size_t anchorIndex, std::size_t fileIndex, bool isExact) const;
	std::string report() const;
	std::string partingWords(std::size_t fileIndex) const;
	std::string whitespaceWords() const;
	std::size_t tailFurtherOn() const;
	// How many lines of that rest match from this line on.
	std::size_t tailFrom(std::size_t fileStart) const;
	std::string apartWords(std::size_t tailStart) const;
	std::string matchedWords() const;
	std::string differingLine() const;
};
