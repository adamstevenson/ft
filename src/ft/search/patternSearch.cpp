#include "patternSearch.h"

#include "clippedLine.h"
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
#include <array>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <unordered_map>

namespace {
	std::string_view withoutEndSpaces(std::string_view line) {
		return line.substr(0, line.find_last_not_of(text::whitespace) + 1);
	}

	const std::string NUMBER_SOUGHT = "~\\\\d|\\d~";

	// How often each of many texts stands in the lines of a file, over one another and inside longer texts too. All of
	// them are looked for in one pass over a line (Aho-Corasick), which takes about as long for a thousand as for one.
	class textCounter {
	public:
		explicit textCounter(matchPage::repeats counted) : countsWholeWords(counted == matchPage::repeats::WHOLE_WORDS) {}

		// False once there are enough texts for one pass; the first is always taken. It must outlive the counter.
		bool add(std::string_view text);
		// Between the last text and the first line.
		void link();
		void read(std::string_view line);
		// Of each text, in the order they were added, once the last line is read.
		std::vector<long long> counts();

	private:
		// A byte of the texts takes 24 bytes of memory here.
		static constexpr std::size_t MOST_BYTES = 1048576;
		// A text from here on is looked for by itself: few lines are as long.
		static constexpr std::size_t LONG_BYTES = 65536;

		// The start of one or more texts; the first node is that of no byte.
		struct node {
			long long visits = 0;
			std::uint32_t child = 0;
			std::uint32_t sibling = 0;
			// The longest end of this start that is a start too.
			std::uint32_t shorter = 0;
			char byte = 0;
		};
		struct soughtText {
			std::string_view text;
			// 0 for a long text, which is counted here.
			std::uint32_t node = 0;
			long long count = 0;
		};

		bool countsWholeWords;
		std::vector<node> nodes{1};
		// The nodes of one byte.
		std::array<std::uint32_t, 256> starts{};
		// Every node but the first, the shorter starts before the longer ones.
		std::vector<std::uint32_t> byLength;
		std::vector<soughtText> texts;
		std::vector<std::size_t> longTexts;
		std::size_t byteCount = 0;
		std::size_t shortestBytes = SIZE_MAX;

		std::uint32_t childOf(std::uint32_t parent, char byte) const;
		std::uint32_t madeChildOf(std::uint32_t parent, char byte);
		std::uint32_t after(std::uint32_t reached, char byte) const;
	};

	bool textCounter::add(std::string_view text) {
		if(!texts.empty() && byteCount + text.size() > MOST_BYTES) return false;
		byteCount += text.size();
		shortestBytes = std::min(shortestBytes, text.size());
		soughtText sought{text};
		if(text.size() >= LONG_BYTES) {
			longTexts.push_back(texts.size());
		} else {
			for(const char byte : text) sought.node = madeChildOf(sought.node, byte);
		}
		texts.push_back(sought);
		return true;
	}

	std::uint32_t textCounter::childOf(std::uint32_t parent, char byte) const {
		if(parent == 0) return starts[static_cast<unsigned char>(byte)];
		std::uint32_t child = nodes[parent].child;
		while(child != 0 && nodes[child].byte != byte) child = nodes[child].sibling;
		return child;
	}

	std::uint32_t textCounter::madeChildOf(std::uint32_t parent, char byte) {
		if(const std::uint32_t known = childOf(parent, byte)) return known;
		const std::uint32_t made = static_cast<std::uint32_t>(nodes.size());
		node child;
		child.byte = byte;
		child.sibling = nodes[parent].child;
		nodes.push_back(child);
		nodes[parent].child = made;
		if(parent == 0) starts[static_cast<unsigned char>(byte)] = made;
		return made;
	}

	// The longest start the bytes read end in, one byte further.
	std::uint32_t textCounter::after(std::uint32_t reached, char byte) const {
		while(reached != 0) {
			if(const std::uint32_t longer = childOf(reached, byte)) return longer;
			reached = nodes[reached].shorter;
		}
		return childOf(0, byte);
	}

	void textCounter::link() {
		byLength.reserve(nodes.size());
		for(std::uint32_t child = nodes[0].child; child != 0; child = nodes[child].sibling) byLength.push_back(child);
		for(std::size_t index = 0; index < byLength.size(); index++) {
			const node& parent = nodes[byLength[index]];
			for(std::uint32_t child = parent.child; child != 0; child = nodes[child].sibling) {
				nodes[child].shorter = after(parent.shorter, nodes[child].byte);
				byLength.push_back(child);
			}
		}
	}

	void textCounter::read(std::string_view line) {
		const std::size_t size = line.size();
		if(size < shortestBytes) return;
		std::uint32_t reached = 0;
		for(std::size_t index = 0; index < size; index++) {
			reached = after(reached, line[index]);
			const bool isWordCut = countsWholeWords && index + 1 < size && text::isWordByte(line[index])
				&& text::isWordByte(line[index + 1]);
			if(!isWordCut) nodes[reached].visits++;
		}
		for(const std::size_t place : longTexts) {
			soughtText& sought = texts[place];
			std::string_view rest = line;
			while(rest.size() >= sought.text.size()) {
				const void* found = ::memmem(rest.data(), rest.size(), sought.text.data(), sought.text.size());
				if(found == nullptr) break;
				sought.count++;
				rest.remove_prefix(static_cast<std::size_t>(static_cast<const char*>(found) - rest.data()) + sought.text.size());
			}
		}
	}

	// Where a start was reached, each shorter one it ends in stands as well.
	std::vector<long long> textCounter::counts() {
		for(auto longest = byLength.rbegin(); longest != byLength.rend(); ++longest) {
			nodes[nodes[*longest].shorter].visits += nodes[*longest].visits;
		}
		std::vector<long long> counted;
		for(const soughtText& sought : texts) {
			long long count = sought.count;
			if(sought.node != 0) count = nodes[sought.node].visits;
			counted.push_back(count);
		}
		return counted;
	}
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

std::vector<matchPage::row> matchPage::takeRows(std::size_t from) {
	const auto first = rows.begin() + static_cast<std::ptrdiff_t>(from);
	std::vector<row> taken(std::make_move_iterator(first), std::make_move_iterator(rows.end()));
	rows.erase(first, rows.end());
	return taken;
}

void matchPage::tagRepeats(std::size_t from, const streamOpener& open, const std::string& needle, repeats counted) {
	std::unordered_map<std::string_view, long long> copies;
	const std::size_t rowTotal = rows.size();
	for(std::size_t index = from; index < rowTotal; index++) {
		const std::string_view text = withoutEndSpaces(rows[index].data);
		if(rows[index].isAnchor && !text.empty()) copies[text] = 0;
	}
	auto next = copies.begin();
	while(next != copies.end()) {
		textCounter counter(counted);
		auto each = next;
		while(next != copies.end() && counter.add(next->first)) ++next;
		counter.link();
		const std::unique_ptr<byteStream> stream = open();
		lineScan lines(*stream, std::string(withoutEndSpaces(needle)));
		std::string_view line;
		while(lines.next(line)) counter.read(line);
		for(const long long count : counter.counts()) {
			each->second = count;
			++each;
		}
	}
	for(std::size_t index = from; index < rowTotal; index++) {
		row& row = rows[index];
		const auto known = copies.find(withoutEndSpaces(row.data));
		if(!row.isAnchor || known == copies.end()) continue;
		const long long count = known->second;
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

void matchPage::print(const std::vector<row>& rows) {
	for(const row& row : rows) {
		if(row.isLabel) {
			ftReport::label(row.shown);
			continue;
		}
		ftReport::row(row.shown, row.data);
		ftReport::file(row.path);
	}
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
	if(shape.tagsRepeats) tagRepeats(path, firstRow);
	if(shape.context > 0) showInContext(path, page.takeRows(firstRow));
	return matchCount;
}

void patternSearch::tagRepeats(const std::string& path, std::size_t firstRow) {
	if(files::size(path) > guardLimit::LARGEST_FILE) {
		untagged.push_back(path);
		return;
	}
	matchPage::repeats counted = matchPage::repeats::ANYWHERE;
	if(shape.context > 0) counted = matchPage::repeats::WHOLE_WORDS;
	page.tagRepeats(firstRow, [&]() { return targets.open(path); }, needle, counted);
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
		if(searched.mayPass) passingCount++;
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
		long long passingCount = 0;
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
			if(searched.mayPass) read.passingCount++;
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
		passingCount += read.passingCount;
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
	const bool isLeftOut = !isGivenUp && isMatched == shape.isInverted;
	const bool countsPassing = shape.isInverted && filter.filters();
	if(isLeftOut && !countsPassing) return {line, place, isMatched, false, false, false};
	const lineFilter::verdict verdict = filter.judged(line);
	const bool mayPass = countsPassing && verdict != lineFilter::verdict::LEFT_OUT;
	if(isLeftOut) return {line, place, isMatched, false, false, mayPass};
	const bool passes = verdict == lineFilter::verdict::KEPT;
	const bool isUnchecked = verdict == lineFilter::verdict::UNCHECKED || (isGivenUp && passes);
	return {line, place, isMatched, passes && !isGivenUp, isUnchecked, mayPass};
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

Strings patternSearch::matchesWithText(std::string_view line) {
	const Strings values = regexTools::matchedValues(pattern, line);
	if(regex::lastFailed()) {
		uncheckedCount++;
		return {};
	}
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

void patternSearch::showInContext(const std::string& path, const std::vector<matchPage::row>& matches) {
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
		if(lastShown > 0 && number > lastShown + 1) page.add({.path = path, .shown = "--\n", .data = "", .isLabel = true});
		lastShown = number;
		if(!isBeforeMatch || number < match->number) {
			page.add({.path = path, .shown = contextLine(line, {source, number}), .data = "", .isLabel = true});
			continue;
		}
		page.add(*match);
		contextEnd = number + shape.context;
		++match;
	}
}

// Context prints as path-n-content, or n-content for one file. A line that matches too, but is on another page, keeps
// the colons of a match.
std::string patternSearch::contextLine(std::string_view line, const linePlace& place) const {
	const searchedLine looked = lookAt(line, place);
	std::string separator = "-";
	if(looked.isKept) separator = ":";
	return place.lead(separator) + clippedLine::besideMatch(looked.text, shape.clip).text + "\n";
}
