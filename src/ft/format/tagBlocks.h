#pragma once
#include "bracedBlocks.h"
#include "tagReader.h"

#include <utility>

// Elements between <name> and </name>, and the braces of the scripts and styles a page holds.
class tagBlocks : public blockStyle {
public:
	explicit tagBlocks(tagNames names = {}) : names(std::move(names)) {}

	std::vector<lineBlock> openedAtEach(const lineViews& lines, const std::vector<std::size_t>& starts) const override;
	std::vector<lineSpan> all(const lineViews& lines) const override;
	// Knows the comments of the markup alone: an apostrophe or a /* between tags is no more than that.
	const codeLexis* language() const override;

private:
	tagNames names;
	bracedBlocks scripts{codeLexis{.hasPlainUrls = true, .isJavascript = true}};

	// Sets the last line of each element that is closed; tagsAt says where in its first line each one's tag starts.
	void findEnds(const lineViews& lines, const std::vector<std::size_t>& tagsAt, std::vector<lineBlock>& found) const;
	void addScript(const lineViews& lines, const tagReader::piece& element, std::vector<lineSpan>& spans) const;
};
