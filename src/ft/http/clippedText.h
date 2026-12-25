#pragma once
#include <string>

// The start of a text up to so many bytes, cut between two characters, and the bytes left out.
struct clippedText {
	std::string kept;
	std::size_t left = 0;

	static clippedText of(const std::string& text, std::size_t limit);
	// "1200 more bytes" and the words that follow; nothing for a text that is whole.
	void noteLeft(const std::string& words) const;
};

// A clippedText as it is written piece by piece. What will be cut off is counted and not kept, as a deep indentation
// makes a text many times as long as what it lays out.
class clippedWriter {
public:
	explicit clippedWriter(std::size_t limit) : limit(limit) {}

	void add(std::string_view text);
	void addSpaces(std::size_t count);
	clippedText finished() const;

private:
	std::size_t limit;
	// One byte past the limit, which tells whether a character is cut there.
	std::string start;
	std::size_t size = 0;

	std::size_t room() const { return limit + 1 - start.size(); }
};
