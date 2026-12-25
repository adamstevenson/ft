#include "bracedBlocks.h"

#include "bracePairs.h"
#include "openDeclarations.h"
#include "sharedReading.h"

#include <algorithm>
#include <utility>

std::vector<lineBlock> bracedBlocks::openedAtEach(const lineViews& lines,
	const std::vector<std::size_t>& starts) const {
	const std::size_t lineCount = lines.size();
	std::vector<lineBlock> found;
	found.reserve(starts.size());
	for(const std::size_t start : starts) found.push_back({start, lineCount - 1, "block not closed — shown to EOF"});
	codeLines code(lines, lexis);
	sharedReading<openDeclarations>::run(lexis, found, lineCount, openDeclarations(lines, lexis, code, found));
	return found;
}

std::vector<lineSpan> bracedBlocks::all(const lineViews& lines) const {
	codeReader reader(lexis);
	const auto holdsMark = [](std::string_view line) { return text::contains(line, "<?"); };
	if(lexis.isInPages && std::any_of(lines.begin(), lines.end(), holdsMark)) reader.startInPage();
	bracePairs pairs(lines, lexis);
	const std::size_t lineCount = lines.size();
	for(std::size_t index = 0; index < lineCount; index++) {
		if(lexis.hasPreprocessor && !reader.isAwayFromCode()) pairs.meet(conditionalCode::of(lines[index]));
		pairs.startLine(index, reader.isInText());
		reader.readLine(lines[index], [&pairs](char character, std::size_t) { pairs.take(character); });
	}
	return std::move(pairs).found();
}
