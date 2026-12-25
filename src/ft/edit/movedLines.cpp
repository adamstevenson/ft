#include "movedLines.h"

#include "text.h"
#include "wording.h"

#include <algorithm>
#include <cstdint>
#include <unordered_set>

namespace {
	// A shorter run is a swap of statements, too small to be taken for a misplaced block.
	constexpr std::size_t SHORTEST_RUN = 3;
	// Past this many lines on a side the comparison costs more than the note is worth.
	constexpr std::size_t MOST_LINES = 400;
	constexpr std::size_t LINE_CLIP = 40;

	bool isLetter(char character) {
		return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
	}
}

movedLines::movedLines(std::string_view before, std::string_view after)
	: oldLines(linesOf(before)), newLines(linesOf(after)), newOfOld(oldLines.size()), oldOfNew(newLines.size()) {}

std::string movedLines::words(std::string_view before, std::string_view after) {
	movedLines moved(before, after);
	if(!moved.isWorthComparing()) return "";
	moved.keepCommonOrder();
	const std::optional<movedRun> run = moved.firstRun();
	if(!run) return "";
	return moved.runWords(*run);
}

std::vector<movedLines::textLine> movedLines::linesOf(std::string_view text) {
	std::vector<textLine> lines;
	for(const std::string& line : text::split("\n", text)) {
		const std::string trimmed = text::trim(line);
		if(!trimmed.empty()) lines.push_back({trimmed, text::leadingRun(line, " \t")});
	}
	return lines;
}

// Whether the sides are small enough to compare and share enough lines for a run to have moved.
bool movedLines::isWorthComparing() const {
	if(oldLines.size() > MOST_LINES || newLines.size() > MOST_LINES) return false;
	std::unordered_set<std::string> written;
	for(const textLine& line : newLines) written.insert(line.text);
	const auto shared = std::count_if(oldLines.begin(), oldLines.end(),
		[&](const textLine& line) { return written.contains(line.text); });
	return static_cast<std::size_t>(shared) >= SHORTEST_RUN;
}

// The longest common subsequence of the two sides' lines: the lines the edit keeps in their order.
void movedLines::keepCommonOrder() {
	const std::size_t oldCount = oldLines.size();
	const std::size_t newCount = newLines.size();
	std::vector<std::vector<int>> lengths(oldCount + 1, std::vector<int>(newCount + 1, 0));
	for(std::size_t i = oldCount; i-- > 0;) {
		for(std::size_t j = newCount; j-- > 0;) {
			lengths[i][j] = std::max(lengths[i + 1][j], lengths[i][j + 1]);
			if(oldLines[i].text == newLines[j].text) lengths[i][j] = lengths[i + 1][j + 1] + 1;
		}
	}
	std::size_t i = 0;
	std::size_t j = 0;
	while(i < oldCount && j < newCount) {
		if(oldLines[i].text == newLines[j].text) {
			newOfOld[i] = j;
			oldOfNew[j] = i;
			i++;
			j++;
		} else if(lengths[i + 1][j] >= lengths[i][j + 1]) {
			i++;
		} else {
			j++;
		}
	}
}

// The first run, in the new side's order, that both sides hold and the edit does not keep in order.
std::optional<movedLines::movedRun> movedLines::firstRun() const {
	const std::size_t oldCount = oldLines.size();
	const std::size_t newCount = newLines.size();
	for(std::size_t newStart = 0; newStart < newCount; newStart++) {
		for(std::size_t oldStart = 0; oldStart < oldCount; oldStart++) {
			const std::size_t length = runLength(oldStart, newStart);
			if(length >= SHORTEST_RUN) return movedRun{oldStart, newStart, length};
		}
	}
	return std::nullopt;
}

// How many lines from these on are alike, and kept by neither side.
std::size_t movedLines::runLength(std::size_t oldStart, std::size_t newStart) const {
	const std::size_t room = std::min(oldLines.size() - oldStart, newLines.size() - newStart);
	std::size_t length = 0;
	while(length < room && !newOfOld[oldStart + length] && !oldOfNew[newStart + length]
		&& oldLines[oldStart + length].text == newLines[newStart + length].text) {
		length++;
	}
	return length;
}

std::string movedLines::runWords(const movedRun& run) const {
	// The kept lines the run crossed, nearest first.
	std::vector<std::size_t> below;
	std::vector<std::size_t> above;
	const std::size_t oldCount = oldLines.size();
	for(std::size_t kept = 0; kept < oldCount; kept++) {
		if(!newOfOld[kept]) continue;
		if(kept >= run.oldStart + run.length && *newOfOld[kept] < run.newStart) below.push_back(kept);
		if(kept < run.oldStart && *newOfOld[kept] >= run.newStart + run.length) above.insert(above.begin(), kept);
	}
	const std::string moved = "moved "
		+ quantity::of(run.length, "unchanged line", "unchanged lines") + " ("
		+ utf8Text::clipped(oldLines[run.oldStart].text, LINE_CLIP) + " …)";
	if(!below.empty()) return moved + " from above " + outermost(below) + " to below it";
	if(!above.empty()) return moved + " from below " + outermost(above) + " to above it";
	return "";
}

// Of the lines crossed, the least indented one holding a word; the nearest when none does.
std::string movedLines::outermost(const std::vector<std::size_t>& crossed) const {
	std::size_t chosen = crossed[0];
	std::size_t chosenIndent = SIZE_MAX;
	for(const std::size_t line : crossed) {
		const textLine& candidate = oldLines[line];
		const bool holdsWord = std::any_of(candidate.text.begin(), candidate.text.end(), isLetter);
		if(!holdsWord || candidate.indent >= chosenIndent) continue;
		chosen = line;
		chosenIndent = candidate.indent;
	}
	return utf8Text::clipped(oldLines[chosen].text, LINE_CLIP);
}
