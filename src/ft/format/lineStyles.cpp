#include "lineStyles.h"

#include "fencedPassages.h"
#include "openIndents.h"
#include "openStatements.h"
#include "regex.h"
#include "sharedReading.h"

#include <algorithm>

namespace {
	const std::string DOLLAR_DELIMITER = "~^\\s*delimiter\\s+\\$~i";
	const codeLexis SQL{.lineComments = {"--", "#"}, .quotes = "'\"`", .longQuotes = "'\"`",
		.rawTextAt = rawText::ofSql, .hasEscapeClauses = true};
	// Where $$ ends the statements, it opens no text.
	const codeLexis SQL_ENDED_BY_DOLLARS{.lineComments = {"--", "#"}, .quotes = "'\"`", .longQuotes = "'\"`",
		.hasEscapeClauses = true};

	// Whether '...\' is a whole text depends on the database, and # on whether it is MySQL. A text misread from one line
	// to the next would hide the statements up to the next quote, so here each ends with its line.
	const codeLexis SQL_LINE_BY_LINE{.lineComments = {"--"}, .quotes = "'\"`", .longQuotes = ""};

	const codeLexis& lexisOf(const lineViews& lines) {
		const bool endsInDollars = std::any_of(lines.begin(), lines.end(),
			[](std::string_view line) { return text::contains(line, "$") && regex::matches(DOLLAR_DELIMITER, line); });
		if(endsInDollars) return SQL_ENDED_BY_DOLLARS;
		return SQL;
	}

	std::vector<lineBlock> blocksAt(const std::vector<std::size_t>& starts) {
		std::vector<lineBlock> found;
		found.reserve(starts.size());
		for(const std::size_t start : starts) found.push_back({start, start, ""});
		return found;
	}

	// Reads the blocks that open at the first lines of found, in order. readLine reads the line of a number for those
	// that are open.
	template<typename openBlocks, typename lineReader>
	void readBlocks(openBlocks open, const std::vector<lineBlock>& found, std::size_t lineCount,
		const lineReader& readLine) {
		const std::size_t blockCount = found.size();
		std::size_t begun = 0;
		std::size_t index = 0;
		while(index < lineCount && (begun < blockCount || !open.isEmpty())) {
			if(open.isEmpty()) index = found[begun].first;
			readLine(open, index);
			if(begun < blockCount && found[begun].first == index) {
				open.open(begun);
				begun++;
			}
			index++;
		}
		open.endText();
	}

	// For each line whether it goes on with a text opened above it.
	std::vector<bool> linesInTexts(const lineViews& lines, const codeLexis& texts) {
		std::vector<bool> isInText;
		isInText.reserve(lines.size());
		codeReader reader(texts);
		for(const std::string_view line : lines) {
			isInText.push_back(reader.isInText());
			reader.readLine(line, [](char, std::size_t) {});
		}
		return isInText;
	}

	std::vector<lineBlock> statementsAt(const lineViews& lines, const std::vector<std::size_t>& starts,
		const codeLexis& lexis) {
		std::vector<lineBlock> found = blocksAt(starts);
		sharedReading<openStatements>::run(lexis, found, lines.size(), openStatements(lines, found));
		return found;
	}
}

std::vector<lineBlock> indentedBlocks::openedAtEach(const lineViews& lines,
	const std::vector<std::size_t>& starts) const {
	std::vector<lineBlock> found = blocksAt(starts);
	const openIndentedBlocks none(lines, found);
	if(texts) {
		sharedReading<openIndentedBlocks>::run(*texts, found, lines.size(), none);
	} else {
		readBlocks(none, found, lines.size(), [](openIndentedBlocks& open, std::size_t index) {
			open.readLine(index, false);
		});
	}
	return found;
}

const codeLexis* indentedBlocks::language() const {
	if(!texts) return nullptr;
	return &*texts;
}

std::vector<lineSpan> indentedBlocks::all(const lineViews& lines) const {
	std::vector<bool> isInText(lines.size(), false);
	if(texts) isInText = linesInTexts(lines, *texts);
	std::vector<std::size_t> starts;
	std::vector<lineSpan> spans;
	const std::size_t lineCount = lines.size();
	for(std::size_t index = 0; index < lineCount; index++) {
		if(isInText[index] || lineShape::isBlank(lines[index])) continue;
		// A comment opens no block, nor does the mark between two YAML documents.
		if(lineShape::firstOf(lines[index]) != '#' && !lines[index].starts_with("---")) {
			starts.push_back(index);
		} else if(lineShape::indentOf(lines[index]) == 0) {
			spans.push_back({index, index});
		}
	}
	std::vector<lineBlock> found = blocksAt(starts);
	readBlocks(openIndentedBlocks(lines, found), found, lineCount,
		[&](openIndentedBlocks& open, std::size_t index) { open.readLine(index, isInText[index]); });
	for(const lineBlock& block : found) {
		// A line that stands alone at the edge is a block of its own.
		const bool isOutermost = lineShape::indentOf(lines[block.first]) == 0;
		if(block.last > block.first || isOutermost) spans.push_back({block.first, block.last});
	}
	std::sort(spans.begin(), spans.end(),
		[](const lineSpan& left, const lineSpan& right) { return left.first < right.first; });
	return spans;
}

std::vector<lineBlock> endedBlocks::openedAtEach(const lineViews& lines, const std::vector<std::size_t>& starts) const {
	std::vector<lineBlock> found = blocksAt(starts);
	sharedReading<openEndedBlocks>::run(texts, found, lines.size(), openEndedBlocks(lines, found));
	return found;
}

std::vector<lineSpan> endedBlocks::all(const lineViews& lines) const {
	const std::vector<bool> isInText = linesInTexts(lines, texts);
	std::vector<std::size_t> starts;
	const std::size_t lineCount = lines.size();
	for(std::size_t index = 0; index < lineCount; index++) {
		const std::string_view line = lines[index];
		const bool isComment = line.substr(lineShape::indentOf(line)).starts_with(comment);
		if(!isInText[index] && !isComment && !lineShape::isBlank(line)) starts.push_back(index);
	}
	std::vector<lineBlock> found = blocksAt(starts);
	readBlocks(openEndedBlocks(lines, found), found, lineCount,
		[&](openEndedBlocks& open, std::size_t index) { open.readLine(index, isInText[index]); });
	std::vector<lineSpan> spans;
	for(const lineBlock& block : found) {
		if(block.last > block.first) spans.push_back({block.first, block.last});
	}
	return spans;
}

std::vector<lineBlock> sectionBlocks::openedAtEach(const lineViews& lines,
	const std::vector<std::size_t>& starts) const {
	std::vector<lineBlock> found;
	for(const std::size_t start : starts) {
		if(regex::matches(header, lines[start])) {
			found.push_back({start, lastOfSection(lines, start), ""});
		} else {
			found.push_back(indentedBlocks().openedAt(lines, start));
		}
	}
	return found;
}

std::size_t sectionBlocks::lastOfSection(const lineViews& lines, std::size_t start) const {
	const std::size_t lineCount = lines.size();
	const std::size_t level = text::leadingRun(lines[start], "#");
	fencedPassages passages;
	std::size_t last = start;
	for(std::size_t index = start + 1; index < lineCount; index++) {
		const std::string_view line = lines[index];
		const bool isFenced = hasFences && passages.holds(line);
		if(!isFenced && regex::matches(header, line) && text::leadingRun(line, "#") <= level) break;
		if(!lineShape::isBlank(line)) last = index;
	}
	return last;
}

std::vector<lineBlock> statementBlocks::openedAtEach(const lineViews& lines,
	const std::vector<std::size_t>& starts) const {
	return statementsAt(lines, starts, lexisOf(lines));
}

const codeLexis* statementBlocks::language() const {
	return &SQL_LINE_BY_LINE;
}

std::vector<lineSpan> statementBlocks::all(const lineViews& lines) const {
	const codeLexis& lexis = lexisOf(lines);
	const codeReader reader(lexis);
	std::vector<lineSpan> spans;
	const std::size_t lineCount = lines.size();
	std::size_t index = 0;
	while(index < lineCount) {
		const std::string_view line = lines[index];
		if(!lineShape::isBlank(line) && !reader.startsComment(line, lineShape::indentOf(line))) {
			const lineBlock statement = statementsAt(lines, {index}, lexis).front();
			spans.push_back({statement.first, statement.last});
			index = statement.last;
		}
		index++;
	}
	return spans;
}
