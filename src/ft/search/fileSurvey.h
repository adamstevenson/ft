#pragma once
#include "secretRules.h"
#include "whitespaceMap.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What the header of a read says of a file's text.
struct headerFacts {
	whitespaceMap whitespace;
	long long byteCount = 0;
	// Whether it ends in a newline, as an empty one is taken to.
	bool hasFinalNewline = true;
	// secretRules::firstToken() of it.
	std::optional<secretRules::token> token;

	static headerFacts of(std::string_view text);
	// Adds those of the text that comes right after this one.
	void append(const headerFacts& later);
	// Takes in a token found further on, which counts only when its format is known better.
	void noteToken(const std::optional<secretRules::token>& later);
	long long lineCount() const { return whitespace.lineCount(); }
};

// The facts of a large file, gathered from its parts by several threads and without holding it, and any lines of it
// after that. A read of a few lines of a log of hundreds of MB takes a few MB so.
class fileSurvey {
public:
	// A longer line may be cut in headText().
	static constexpr long long LONGEST_WHOLE_LINE = 262144;

	// Lines of which very long ones lack their end.
	struct lineHeads {
		std::string text;
		// Of each line cut, by its number, the bytes it has without its line ending.
		std::map<long long, long long> wholeLengths;
	};

	// Nothing for a file that has to be read whole: its text is not UTF-8, or it holds hidden characters that a file of
	// its size is searched for. Nor for one that changes meanwhile.
	static std::optional<fileSurvey> of(const std::string& path, long long size);

	const std::string& path() const { return surveyed; }
	const headerFacts& facts() const { return whole; }
	// The text of these lines, counted from 1, both included; nothing once the file is no longer the one surveyed.
	std::optional<std::string> linesText(long long first, long long last) const;
	// The same lines without holding a very long one.
	std::optional<lineHeads> headText(long long first, long long last) const;

private:
	// The lines that start in one stretch of the file.
	struct part {
		bool isSound = false;
		// The offsets of its first byte and past its last.
		long long start = 0;
		long long end = 0;
		// Past the last byte headText() reads, before the end when the last line is cut.
		long long headEnd = 0;
		// Of that line, 0 when it is not cut.
		long long cutLineLength = 0;
		long long firstLine = 0;
		headerFacts facts;

		long long lastLine() const { return firstLine + facts.lineCount() - 1; }
	};

	std::string surveyed;
	std::vector<part> parts;
	headerFacts whole;

	static part partAt(const std::string& path, std::size_t stretch, long long size);
	static bool isPlain(std::string_view text, long long size);
	// The bytes from one offset to another.
	std::optional<std::string> bytesOf(long long start, long long end) const;
	// Lines out of a text that starts with the first line of a part.
	std::optional<std::string> linesOf(std::string text, const part& from, long long first, long long last) const;
	std::size_t partHolding(long long line) const;
};
