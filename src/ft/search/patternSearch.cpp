#include "patternSearch.h"

#include "clippedLine.h"
#include "encoding.h"
#include "guardLimit.h"
#include "files.h"
#include "fileStretch.h"
#include "ftReport.h"
#include "lineFilter.h"
#include "lineScan.h"
#include "markedLine.h"
#include "regex.h"
#include "regexTools.h"
#include "searchTargets.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>
#include <unordered_map>

namespace {
	std::string_view withoutEndSpaces(std::string_view line) {
		return line.substr(0, line.find_last_not_of(text::whitespace) + 1);
	}

	const std::string NUMBER_SOUGHT = "~\\\\d|\\d~";
}

bool matchPage::admits() {
	seen++;
	if(seen <= offset) return false;
	if(admitted >= limit) {
		capped = true;
		return false;
	}
	admitted++;
	return true;
}

void matchPage::tagRepeats(std::size_t from, byteStream& stream, const std::string& needle) {
	std::unordered_map<std::string_view, long long> copies;
	const std::size_t rowTotal = rows.size();
	for(std::size_t index = from; index < rowTotal; index++) {
		if(rows[index].isAnchor) copies[withoutEndSpaces(rows[index].data)] = 0;
	}
	if(copies.empty()) return;
	lineScan lines(stream, std::string(withoutEndSpaces(needle)));
	std::string_view line;
	while(lines.next(line)) {
		const auto known = copies.find(withoutEndSpaces(encoding::withoutMark(line)));
		if(known != copies.end()) known->second++;
	}
	// What follows the newline that ends the file reads as an empty line to an editor.
	const auto emptyLine = copies.find("");
	if(emptyLine != copies.end() && lines.isLineEnded()) emptyLine->second++;
	for(std::size_t index = from; index < rowTotal; index++) {
		row& row = rows[index];
		if(!row.isAnchor) continue;
		const long long count = copies[withoutEndSpaces(row.data)];
		if(count < 2) continue;
		row.shown.insert(row.shown.size() - 1, "  [" + std::to_string(count)
			+ "x pin @" + std::to_string(row.number) + "]");
	}
}

void matchPage::cutTo(std::size_t most) {
	limit = static_cast<long long>(most);
	if(rows.size() <= most) return;
	rows.resize(most);
	admitted = limit;
	capped = true;
}

void matchPage::print() {
	for(const row& row : rows) {
		ftReport::row(row.shown, row.data);
		ftReport::file(row.path);
	}
	rows.clear();
}

std::string matchPage::shownWords() const {
	if(!capped && offset == 0) return "";
	if(offset == 0) return "; showing the first " + std::to_string(admitted) + among;
	if(admitted == 0) return "; none past offset " + std::to_string(offset);
	return "; showing " + std::to_string(offset + 1) + "-" + std::to_string(offset + admitted) + among;
}

void matchPage::writeCapNote() const {
	if(!capped) return;
	ftReport::note("capped at " + std::to_string(limit) + " matches; offset=" + std::to_string(offset + admitted)
		+ " shows the next page");
}

void matchHints::note(const searchedLine& line, const lineFilter& filter) {
	if(line.isUnchecked) return;
	if(line.isKept && embedded.watches()) embedded.add(line.text, line.place);
	if(!misses.holdsLiteral(line.text)) return;
	const bool passes = line.isKept || (!line.isMatched && filter.keeps(line.text));
	if(passes) misses.note(line.text, line.place, line.isMatched);
}

void matchHints::join(const matchHints& later, long long linesBefore) {
	misses.join(later.misses, linesBefore);
	embedded.join(later.embedded, linesBefore);
}

patternSearch::patternSearch(const std::string& pattern, const std::string& needle, const searchScope& scope,
	matchPage& page)
	: pattern(pattern), needle(needle), shape(scope.shape), filter(scope.filter), targets(scope.targets), page(page),
	placesNumbers(!shape.isInverted && !shape.talliesGroups && regex::matches(NUMBER_SOUGHT, pattern)) {}

void patternSearch::watch(const nearMisses& misses, const embeddedMatches& insideWords) {
	blankHints = {misses, insideWords};
	hints = blankHints;
	// The lines the hints read are looked at too: those that hold a literal, matched or not.
	needle = misses.sharedNeedle(needle);
}

long long patternSearch::searchFile(const std::string& path) {
	const std::size_t firstRow = page.rowCount();
	const long long matchCount = searchLines(path);
	if(shape.countsLines) showCount(path, matchCount);
	if(page.rowCount() == firstRow) return matchCount;
	if(shape.context > 0) showInContext(path, page.takeRows());
	if(shape.tagsRepeats) tagRepeats(path, firstRow);
	return matchCount;
}

void patternSearch::tagRepeats(const std::string& path, std::size_t firstRow) {
	if(files::size(path) > guardLimit::LARGEST_FILE) {
		untagged.push_back(path);
	} else {
		page.tagRepeats(firstRow, *targets.open(path), needle);
	}
}

std::string patternSearch::untaggedWords(const Strings& files) {
	return briefList::ofPaths(files) + ": over " + byteSize::label(guardLimit::LARGEST_FILE)
		+ ", so not checked for repeated lines: a line shown without a tag may stand there more than once";
}

long long patternSearch::searchLines(const std::string& path) {
	const long long size = targets.sizeInStretches(path);
	if(size > 0) return searchStretches(path, size);
	const std::string rowPath = shownPath::of(path);
	const std::unique_ptr<byteStream> stream = targets.open(path);
	lineScan lines(*stream, needle);
	long long matchCount = 0;
	std::string_view line;
	while(lines.next(line)) {
		const searchedLine searched = lookAt(line, {rowPath, lines.number()});
		hints.note(searched, filter);
		if(searched.isUnchecked) uncheckedCount++;
		if(!searched.isKept) continue;
		matchCount++;
		take(path, searched.text, searched.place);
	}
	lineCount += lines.number();
	return matchCount;
}

long long patternSearch::searchStretches(const std::string& path, long long size) {
	struct foundLine {
		std::string_view text;
		// Among the lines of its stretch.
		long long number;
	};
	struct stretchLines {
		std::string text;
		// The matches, where more than their count is wanted.
		std::vector<foundLine> found;
		matchHints hints;
		long long matchCount = 0;
		long long uncheckedCount = 0;
		long long lineCount = 0;
	};
	const bool takesLines = shape.talliesGroups || placesNumbers || !shape.countsLines;
	const std::string rowPath = shownPath::of(path);
	std::vector<std::unique_ptr<stretchLines>> stretches(fileStretch::countIn(size));
	long long linesBefore = 0;
	long long matchCount = 0;
	fileStretch::each(path, size, [&](std::size_t stretch, std::string text) {
		stretches[stretch] = std::make_unique<stretchLines>();
		stretchLines& read = *stretches[stretch];
		read.text = std::move(text);
		read.hints = blankHints;
		lineScan lines(read.text, needle);
		std::string_view line;
		while(lines.next(line)) {
			const searchedLine searched = lookAt(line, {rowPath, lines.number()});
			read.hints.note(searched, filter);
			if(searched.isUnchecked) read.uncheckedCount++;
			if(!searched.isKept) continue;
			read.matchCount++;
			if(takesLines) read.found.push_back({searched.text, lines.number()});
		}
		read.lineCount = lines.number();
		if(read.found.empty()) std::string().swap(read.text);
	}, [&](std::size_t stretch) {
		const stretchLines& read = *stretches[stretch];
		for(const foundLine& line : read.found) take(path, line.text, {rowPath, linesBefore + line.number});
		hints.join(read.hints, linesBefore);
		matchCount += read.matchCount;
		uncheckedCount += read.uncheckedCount;
		linesBefore += read.lineCount;
		stretches[stretch].reset();
	});
	lineCount += linesBefore;
	return matchCount;
}

searchedLine patternSearch::lookAt(std::string_view given, const linePlace& place) const {
	const std::string_view line = markedLine::readFor(pattern, given);
	const bool isMatched = regex::matches(pattern, line);
	const bool isGivenUp = regex::lastFailed();
	if(!isGivenUp && isMatched == shape.isInverted) return {line, place, isMatched, false, false};
	const lineFilter::verdict verdict = filter.judged(line);
	const bool passes = verdict == lineFilter::verdict::KEPT;
	const bool isUnchecked = verdict == lineFilter::verdict::UNCHECKED || (isGivenUp && passes);
	return {line, place, isMatched, passes && !isGivenUp, isUnchecked};
}

void patternSearch::take(const std::string& path, std::string_view line, const linePlace& place) {
	std::vector<std::string_view> groups;
	if(shape.talliesGroups && regex::find(pattern, line, groups)) tally.add(line, groups);
	if(placesNumbers && regex::find(pattern, line, groups)) fields.add(line, groups);
	if(shape.countsLines) return;
	levels.add(line);
	if(shape.showsMatchOnly) {
		showMatchesAlone(path, line, place);
	} else if(page.admits()) {
		show(path, line, place);
	}
}

void patternSearch::showMatchesAlone(const std::string& path, std::string_view line, const linePlace& place) {
	if(page.isCapped()) return;
	const std::string lead = linePlace{linePlace::sourceAmong(targets.paths(), path), place.number}.lead(":");
	for(const std::string& value : matchesWithText(line)) {
		if(page.admits()) page.add({path, lead + value + "\n", value + "\n", place.number});
	}
}

Strings patternSearch::matchesWithText(std::string_view line) const {
	const Strings values = regexTools::matchedValues(pattern, line);
	if(!text::isOneOf("", values)) return values;
	// An empty value may be the first group of a match with text, which counts.
	Strings kept;
	std::size_t place = 0;
	regex::eachSpan(pattern, line, [&](std::size_t start, std::size_t end) {
		if(end > start) kept.push_back(values[place]);
		place++;
		return true;
	});
	return kept;
}

void patternSearch::show(const std::string& path, std::string_view line, const linePlace& place) {
	const std::string source = linePlace::sourceAmong(targets.paths(), path);
	const std::string prefix = linePlace{source, place.number}.lead(":");
	matchPage::row row{path, "", "", place.number};
	const clippedLine clipped = clippedLine::aroundMatches(line, pattern, shape.clip);
	row.shown = prefix + clipped.text + clipped.mark() + "\n";
	// A clipped line is not the file's text any more, so it cannot be pasted as an anchor.
	row.isAnchor = clipped.removed == 0;
	if(row.isAnchor || ftReport::keepsData()) row.data = std::string(line) + "\n";
	page.add(row);
}

// "src/a.php: 3 matching lines": a count row spelled out, since "path:3" is how every other row names line 3.
// Measured: a count of the files holding a character read harbor.txt:1 as line 1 and gave the wrong line.
void patternSearch::showCount(const std::string& path, long long matchCount) {
	if(matchCount == 0 || !page.admits()) return;
	const std::string shown = shownPath::of(path);
	if(shape.namesFiles) {
		page.add({path, shown + "\n", shown + "\n"});
		return;
	}
	std::string counted = quantity::of(matchCount, "matching line", "matching lines");
	if(shape.isInverted) counted = quantity::of(matchCount, "line not matching", "lines not matching");
	page.add({path, shown + ": " + counted + "\n", std::to_string(matchCount) + "\n"});
}

void patternSearch::showInContext(const std::string& path, const std::vector<matchPage::row>& matches) const {
	const std::string source = linePlace::sourceAmong(targets.paths(), path);
	const std::unique_ptr<byteStream> stream = targets.open(path);
	lineScan lines(*stream, "");
	std::string_view line;
	auto match = matches.begin();
	long long lastShown = 0;
	// Where the lines after the last match shown end.
	long long contextEnd = 0;
	while((match != matches.end() || lines.number() < contextEnd) && lines.next(line)) {
		const long long number = lines.number();
		const bool isBeforeMatch = match != matches.end() && number >= match->number - shape.context;
		if(!isBeforeMatch && number > contextEnd) continue;
		if(lastShown > 0 && number > lastShown + 1) ftReport::label("--\n");
		lastShown = number;
		if(!isBeforeMatch || number < match->number) {
			showContextLine(line, {source, number});
			continue;
		}
		ftReport::row(match->shown, match->data);
		ftReport::file(path);
		contextEnd = number + shape.context;
		++match;
	}
}

// Context prints as path-n-content, or n-content for one file. A line that matches too, but is on another page, keeps
// the colons of a match.
void patternSearch::showContextLine(std::string_view line, const linePlace& place) const {
	const searchedLine looked = lookAt(line, place);
	std::string separator = "-";
	if(looked.isKept) separator = ":";
	ftReport::label(place.lead(separator) + clippedLine::besideMatch(looked.text, shape.clip).text + "\n");
}
