#include "blockStyle.h"

std::vector<lineSpan> blockStyle::all(const lineViews&) const {
	return {};
}

lineSpan paragraphBlocks::around(const lineViews& lines, std::size_t index) {
	const std::size_t lineCount = lines.size();
	lineSpan paragraph{index, index};
	while(paragraph.first > 0 && !lineShape::isBlank(lines[paragraph.first - 1])) paragraph.first--;
	while(paragraph.last + 1 < lineCount && !lineShape::isBlank(lines[paragraph.last + 1])) paragraph.last++;
	return paragraph;
}

std::vector<lineBlock> paragraphBlocks::openedAtEach(const lineViews& lines,
	const std::vector<std::size_t>& starts) const {
	std::vector<lineBlock> found;
	for(const std::size_t start : starts) {
		const lineSpan paragraph = around(lines, start);
		found.push_back({paragraph.first, paragraph.last, "no block syntax for this file — showing the paragraph"});
	}
	return found;
}
