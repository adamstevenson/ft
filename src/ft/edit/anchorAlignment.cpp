#include "anchorAlignment.h"

#include "lineLikeness.h"
#include "lineParting.h"
#include "lookAlikes.h"
#include "regex.h"
#include "text.h"
#include "toolMentions.h"

namespace {
	// A larger file gets no alignment: every one of its lines is held, and it is no file an anchor is copied from.
	constexpr std::size_t LARGEST_CONTENT = 1048576;
	// An anchor of thousands of like lines matches as far at each of thousands in the file. The longest run by then is
	// told of, and the search ends in a fraction of a second.
	constexpr std::size_t MOST_COMPARED = 10000000;
	constexpr std::size_t NOT_FOUND = text::npos;
	constexpr std::string_view BLANKS = " \t\r";
	const std::string BLANK_RUNS = "~[ \\t]+~";
	const std::string WORD = "~\\w~";
	// Two lines less alike than this are different lines, not one line copied wrongly.
	constexpr double LEAST_SIMILAR_PERCENT = 80;
	// The same for a line the caller pointed at.
	constexpr double LEAST_SIMILAR_AT_HINT = 60;

	std::string numbered(const std::string& prefix, std::size_t index) {
		return prefix + std::to_string(index + 1);
	}

	std::string quoted(std::string_view line) {
		const std::string trimmed = text::trim(line);
		if(trimmed.empty()) return "(a blank line)";
		return "'" + lineParting::quotable(trimmed) + "'";
	}

	// 4 tabs + "$count = 1000;" + 1 space trailing: the whitespace a terminal hides, counted.
	std::string shownWhitespace(std::string_view line) {
		const std::size_t indent = text::leadingRun(line, " \t");
		std::size_t end = line.find_last_not_of(BLANKS);
		if(end == text::npos || end < indent) {
			end = indent;
		} else {
			end++;
		}
		std::string shown = "no indent";
		if(indent > 0) shown = lineParting::blankWords(line.substr(0, indent));
		shown += " + \"" + text::replace("\t", "\\t", lineParting::quotable(line.substr(indent, end - indent))) + "\"";
		if(end < line.size()) shown += " + " + lineParting::blankWords(line.substr(end)) + " trailing";
		return shown;
	}
}

anchorAlignment::lineList::lineList(const std::string& text) {
	std::string_view left = text;
	while(true) {
		const std::size_t newline = left.find('\n');
		exact.push_back(left.substr(0, newline));
		loose.push_back(regex::replace(BLANK_RUNS, " ", text::trim(lookAlikes::withPlainSpaces(exact.back()), BLANKS)));
		if(newline == text::npos) return;
		left.remove_prefix(newline + 1);
	}
}

std::string anchorAlignment::explain(const std::string& content, const std::string& search) {
	if(content.size() > LARGEST_CONTENT) return "";
	anchorAlignment alignment(content, search);
	alignment.findLongestRun();
	return alignment.report();
}

std::string anchorAlignment::explainAt(const std::string& content, const std::string& search, const lineHint& hint) {
	if(content.size() > LARGEST_CONTENT) return "";
	anchorAlignment alignment(content, search);
	alignment.shift = hint.given - hint.line;
	return alignment.reportAt(hint.line);
}

anchorAlignment::anchorAlignment(const std::string& content, const std::string& search)
	: anchor(search), file(content) {
	if(!text::endsWith(search, "\n")) return;
	anchor.exact.pop_back();
	anchor.loose.pop_back();
}

void anchorAlignment::findLongestRun() {
	for(std::size_t fileStart = 0; fileStart < file.size() && compared < MOST_COMPARED; fileStart++) {
		considerRun(fileStart);
	}
}

// Keeps the run from this line on when it is longer than the one kept, or as long and more exact.
void anchorAlignment::considerRun(std::size_t fileStart) {
	const std::size_t loosely = runFrom(fileStart, false);
	compared += loosely;
	if(loosely < looseRun || loosely == 0) return;
	if(loosely == looseRun && exactRun == looseRun) return;
	const std::size_t exactly = runFrom(fileStart, true);
	compared += exactly;
	if(loosely == looseRun && exactly <= exactRun) return;
	start = fileStart;
	looseRun = loosely;
	exactRun = exactly;
}

std::string anchorAlignment::reportAt(long long line) {
	if(line < 1 || line > static_cast<long long>(file.size())) return "";
	const std::size_t hinted = static_cast<std::size_t>(line) - 1;
	considerRun(hinted);
	for(std::size_t away = 1; away <= static_cast<std::size_t>(lineHint::SLOP); away++) {
		if(hinted >= away) considerRun(hinted - away);
		if(hinted + away < file.size()) considerRun(hinted + away);
	}
	if(looseRun > 0) return report();
	const std::string anchorLine = text::trim(anchor.exact[0]);
	const std::string there = text::trim(file.exact[hinted]);
	if(!lineLikeness::isAtLeast(LEAST_SIMILAR_AT_HINT, anchorLine, there)) return "";
	return differingLine() + fileLine(" is L", hinted) + " " + quoted(there) + " in the file; "
		+ lineParting::words(anchorLine, there);
}

// How many anchor lines in a row match the file from this line on.
std::size_t anchorAlignment::runFrom(std::size_t fileStart, bool isExact) const {
	std::size_t matched = 0;
	while(matched < anchor.size() && fileStart + matched < file.size()
		&& lineMatches(matched, fileStart + matched, isExact)) {
		matched++;
	}
	return matched;
}

// The first anchor line may start mid-line and the last may end mid-line; the lines between are whole.
bool anchorAlignment::lineMatches(std::size_t anchorIndex, std::size_t fileIndex, bool isExact) const {
	std::string_view anchorLine = anchor.loose[anchorIndex];
	std::string_view fileLine = file.loose[fileIndex];
	if(isExact) {
		anchorLine = anchor.exact[anchorIndex];
		fileLine = file.exact[fileIndex];
	}
	const bool isFirst = anchorIndex == 0;
	const bool isLast = anchorIndex + 1 == anchor.size();
	if(isFirst && isLast) return text::contains(fileLine, anchorLine);
	if(isFirst) return text::endsWith(fileLine, anchorLine);
	if(isLast) return text::startsWith(fileLine, anchorLine);
	return fileLine == anchorLine;
}

std::string anchorAlignment::report() const {
	if(looseRun == 0 || exactRun >= anchor.size()) return "";
	if(exactRun < looseRun) return matchedWords() + whitespaceWords();
	if(exactRun == 0) return "";
	const std::size_t fileIndex = start + exactRun;
	if(fileIndex >= file.size()) return matchedWords() + differingLine() + " is past the end of the file";
	const std::size_t tailStart = tailFurtherOn();
	if(tailStart != NOT_FOUND) return matchedWords() + apartWords(tailStart);
	return matchedWords() + differingLine() + fileLine(" is L", fileIndex)
		+ " " + quoted(file.exact[fileIndex]) + " in the file" + partingWords(fileIndex);
}

// "; first difference at character 27: ..." when the two lines are nearly the same, else ''. Measured: one last line full
// of quotes and backslashes was sent wrong 16 times over, though the edit left it as it was.
std::string anchorAlignment::partingWords(std::size_t fileIndex) const {
	const std::string anchorLine = text::trim(anchor.exact[exactRun]);
	const std::string fileLine = text::trim(file.exact[fileIndex]);
	if(!lineLikeness::isAtLeast(LEAST_SIMILAR_PERCENT, anchorLine, fileLine)) return "";
	const std::string words = "; " + lineParting::words(anchorLine, fileLine);
	if(exactRun == 1 || exactRun + 1 < anchor.size()) return words;
	return words + "; if the edit leaves this line as it is, end the anchor and the replacement before it";
}

std::string anchorAlignment::whitespaceWords() const {
	const std::size_t fileIndex = start + exactRun;
	const std::string anchorLine = text::trim(anchor.exact[exactRun]);
	const std::string there = text::trim(file.exact[fileIndex]);
	std::string parting;
	// Indentation is counted below; blanks inside the line are not seen in it.
	if(!text::contains(there, anchorLine)) parting = "; " + lineParting::words(anchorLine, there);
	if(!parting.empty() && lookAlikes::withPlainSpaces(there) != there) {
		return numbered("anchor line ", exactRun) + fileLine(" is L", fileIndex) + " but for its spaces" + parting;
	}
	return numbered("anchor line ", exactRun) + fileLine(" differs from L", fileIndex)
		+ " only in whitespace" + fileLine(" — file L", fileIndex) + ": " + shownWhitespace(file.exact[fileIndex])
		+ "; anchor: " + shownWhitespace(anchor.exact[exactRun]) + parting
		+ "." + toolMentions::advice(" Copy the anchor verbatim from ft_show output.");
}

// Where the rest of the anchor, from its first differing line on, matches further down the file; NOT_FOUND when it
// does not, or when it holds no word (a lone brace or blank line matches all over a file).
std::size_t anchorAlignment::tailFurtherOn() const {
	bool holdsWord = false;
	for(std::size_t index = exactRun; index < anchor.size(); index++) {
		holdsWord = holdsWord || regex::matches(WORD, anchor.exact[index]);
	}
	if(!holdsWord) return NOT_FOUND;
	const std::size_t tailSize = anchor.size() - exactRun;
	std::size_t laid = 0;
	for(std::size_t tailStart = start + exactRun + 1; tailStart + tailSize <= file.size(); tailStart++) {
		const std::size_t matched = tailFrom(tailStart);
		if(matched == tailSize) return tailStart;
		laid += matched;
		if(laid >= MOST_COMPARED) return NOT_FOUND;
	}
	return NOT_FOUND;
}

std::size_t anchorAlignment::tailFrom(std::size_t fileStart) const {
	std::size_t index = exactRun;
	while(index < anchor.size() && lineMatches(index, fileStart + index - exactRun, true)) index++;
	return index - exactRun;
}

// "anchor line 6 'x()' is at L14, not L9: L9-13 lie between, from 'y()'. ..." for an anchor that joins two places.
std::string anchorAlignment::apartWords(std::size_t tailStart) const {
	const std::size_t fileIndex = start + exactRun;
	std::string tail = differingLine() + " is at";
	if(anchor.size() - exactRun > 1) {
		tail = numbered("anchor lines ", exactRun) + "-" + std::to_string(anchor.size()) + " start at";
	}
	std::string between = fileLine("L", fileIndex);
	if(tailStart != fileIndex + 1) between += fileLine("-", tailStart - 1);
	return tail + fileLine(" L", tailStart) + fileLine(", not L", fileIndex) + ": " + between + " lie between, from "
		+ quoted(file.exact[fileIndex]) + ". The anchor joins two places that are apart in the file: send each place as"
		" its own op, and leave " + between + " as they are";
}

// "anchor lines 1-9 match L26-34; ", or '' when the first line already differs.
std::string anchorAlignment::matchedWords() const {
	if(exactRun == 0) return "";
	if(exactRun == 1) return fileLine("anchor line 1 matches L", start) + "; ";
	return "anchor lines 1-" + std::to_string(exactRun) + fileLine(" match L", start)
		+ fileLine("-", start + exactRun - 1) + "; ";
}

// "L14" after the words before it.
std::string anchorAlignment::fileLine(const std::string& prefix, std::size_t index) const {
	return prefix + std::to_string(static_cast<long long>(index) + 1 + shift);
}

std::string anchorAlignment::differingLine() const {
	return numbered("anchor line ", exactRun) + " " + quoted(anchor.exact[exactRun]);
}
