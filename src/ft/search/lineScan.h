#pragma once
#include "byteStream.h"
#include "text.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

// The lines of a stream or a text that hold a needle, in order with their numbers, or every line for the needle ''.
// The lines between are never looked at one by one, which is most of a search's work.
class lineScan {
public:
	lineScan(byteStream& stream, const std::string& needle) : stream(&stream), needle(needle) {}
	// The text must outlive the scan.
	lineScan(std::string_view text, const std::string& needle) : needle(needle), block(text) {}

	// The next line, without its line ending. The view holds until the next call.
	bool next(std::string_view& line);
	// The number of the line next() gave, counted from 1.
	long long number() const { return lineCount; }
	// Whether the line next() gave ends in a newline, as every line but a file's last one does.
	bool isLineEnded() const { return lineEnded; }
	// The next whole lines of a stream as one text, in place of next(). The view holds until the next call.
	bool nextLines(std::string_view& lines);

private:
	byteStream* stream = nullptr;
	std::string needle;
	// Whole lines, looked at up to at.
	std::string_view block;
	std::size_t at = 0;
	long long lineCount = 0;
	bool lineEnded = false;
	// What the stream gave past the last whole line, and a line put together from two reads of it.
	std::string_view unread;
	std::string carried;
	bool isCarriedDone = false;

	bool nextBlock();
	// Moves to the start of the next line of the block that holds the needle.
	bool seekNeedle();
};

// Several delimited patterns read as one search: a line matches when any of them does, and every line when there are
// none.
class lineMatcher {
public:
	using visitor = std::function<void(long long number, std::string_view line)>;
	// Answers whether it wants more.
	using taker = std::function<bool(long long number, std::string_view line)>;

	explicit lineMatcher(const Strings& patterns);

	// For each of many texts whether a pattern matches it.
	std::vector<bool> matchesAmong(const std::vector<std::string_view>& texts) const;
	// Whether any line does, or may: one PCRE gave up on.
	bool matchesIn(std::string_view text) const;
	// Each line a pattern matches, in order.
	void each(std::string_view text, const visitor& visit) const;
	void each(byteStream& stream, const visitor& visit) const;
	// The same until the taker has enough.
	void eachWhile(byteStream& stream, const taker& take) const;

private:
	struct sought {
		// '' matches every line.
		std::string pattern;
		// patternLiteral::required() of it.
		std::string needle;

		bool matches(std::string_view line) const;
	};

	// At least one. With several, each runs over all lines before the next one does: PCRE keeps a few hundred patterns
	// compiled, and to change the pattern with every line would compile more than those anew for each.
	std::vector<sought> patterns;

	// These answer whether the taker still wants more.
	bool eachOf(const sought& pattern, lineScan lines, const taker& take) const;
	bool eachOfAny(std::string_view text, long long linesBefore, const taker& take) const;
};
