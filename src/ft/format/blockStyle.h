#pragma once
#include "lineBlock.h"

#include <vector>

struct codeLexis;

// How a format shows where a block of lines ends: by braces, by indentation, by a closing word or tag.
class blockStyle {
public:
	virtual ~blockStyle() = default;

	// The declaration at each of these lines, given in order, with the body it opens; its own lines alone when it opens
	// none. What stands above a line does not count for it.
	virtual std::vector<lineBlock> openedAtEach(const lineViews& lines,
		const std::vector<std::size_t>& starts) const = 0;
	lineBlock openedAt(const lineViews& lines, std::size_t start) const { return openedAtEach(lines, {start}).front(); }
	// Every block of a text, for finding the one around a line. None for a style whose blocks are too long to stand
	// for a line inside them, such as the sections of a document: the paragraph does.
	virtual std::vector<lineSpan> all(const lineViews& lines) const;
	// Whether a block found is more than the paragraph the line is in.
	virtual bool isKnown() const { return true; }
	// How the language sets texts and comments apart from code; null for a style that does not tell them.
	virtual const codeLexis* language() const { return nullptr; }
};

// For a text with no block syntax ft knows.
class paragraphBlocks : public blockStyle {
public:
	static lineSpan around(const lineViews& lines, std::size_t index);

	std::vector<lineBlock> openedAtEach(const lineViews& lines, const std::vector<std::size_t>& starts) const override;
	bool isKnown() const override { return false; }
};
