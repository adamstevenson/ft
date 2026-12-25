#pragma once
#include "blockStyle.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Finds lines of a file by their content rather than their numbers. This is the shared engine behind 'ft def',
// 'ft show --around', 'ft show --from/--to' and 'ft grep --block' — the one recurring read shape (locate a symbol,
// then read the block around it) done in a single call.
class blockResolver {
public:
	// The lines of a text, read \r\n as \n; a final newline starts no line of its own.
	static lineViews linesOf(std::string_view text);
	// A flag value written the sed way, /re/, becomes a PCRE; a bare value is taken as a regex as it is.
	static std::string patternFromFlag(const std::string& value);
	// The first line at or after from that the pattern matches; text::npos for none.
	static std::size_t findFirstMatch(const lineViews& lines, const std::string& pattern, std::size_t from = 0);
	static std::vector<std::size_t> allMatches(const lineViews& lines, const std::string& pattern);
};

// The block that contains a line, for one or many lines of one text, whose blocks are read once. The line may sit
// inside the block, not on its header.
class containingBlocks {
public:
	// The lines and the style must outlive it.
	containingBlocks(const lineViews& lines, const blockStyle& style);

	// The innermost block around the line, or its paragraph when it is in none.
	lineBlock around(std::size_t index);
	// The same, but for a line directly in the body of a class the member there, with the comment above it: one between
	// two methods gave the whole class, hundreds of lines.
	lineBlock memberAround(std::size_t index);

private:
	const lineViews& lines;
	const blockStyle& style;
	// The shortest first; of two as long, the one that closes first.
	std::vector<lineSpan> spans;
	// For each line the place of the first span around it, as many as there are spans for none.
	std::vector<std::size_t> innermost;
	// The one found last, for the other lines in it.
	std::optional<lineBlock> paragraph;

	void findInnermost();
	lineBlock paragraphAround(std::size_t index) const;
	// Where the members of a class begin; past the end of any other block.
	std::size_t bodyOf(const lineBlock& block) const;
};
