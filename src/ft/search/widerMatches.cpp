#include "widerMatches.h"

#include "blockResolver.h"
#include "carriageReturns.h"
#include "clippedLine.h"
#include "decodedFile.h"
#include "encoding.h"
#include "fail.h"
#include "fileFormats.h"
#include "ftReport.h"
#include "inputSample.h"
#include "literalMisses.h"
#include "markedLine.h"
#include "orderedMap.h"
#include "patternLimit.h"
#include "regex.h"
#include "regexTools.h"
#include "searchTargets.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>
#include <optional>
#include <set>

namespace {
	// A match in a text: its bytes, less newlines at the end, and the lines it covers, counted from 0.
	struct coveredLines {
		std::size_t start;
		std::size_t end;
		std::size_t first;
		std::size_t last;

		bool isEmpty() const { return start == end; }
	};

	// Prints a line of the file with the text shown of it.
	void printLine(const linePlace& place, const std::string& separator, std::string_view line, const clippedLine& shown) {
		ftReport::row(place.lead(separator) + shown.text + shown.mark() + "\n", std::string(line) + "\n");
	}

	// " in src/a.php" when that is the one file searched, whose rows do not name it.
	std::string inOnlyFile(const Strings& paths) {
		if(paths.size() != 1) return "";
		return " in " + shownPath::of(paths[0]);
	}

	void noteLimit(long long limit) {
		ftReport::note("stopped at limit " + std::to_string(limit) + "; raise limit to see more");
	}

	// The first matches in the text, at most most. An empty one stands for its line, so it counts once a line, and not
	// on a line that a match with text covers.
	std::vector<coveredLines> matchesIn(std::string_view content, std::size_t lineCount, const std::string& pattern,
		std::size_t most) {
		std::vector<coveredLines> found;
		std::size_t line = 0;
		std::size_t countedTo = 0;
		regex::eachSpan(pattern, content, [&](std::size_t start, std::size_t end) {
			line += static_cast<std::size_t>(text::countOf(content.substr(countedTo, start - countedTo), "\n"));
			countedTo = start;
			// Past the newline that ends the text there is no line.
			if(line >= lineCount) return false;
			const std::string matched = text::trimRight(content.substr(start, end - start), "\n");
			const std::size_t further = static_cast<std::size_t>(text::countOf(matched, "\n"));
			const coveredLines match{start, start + matched.size(), line, line + further};
			const bool isOnShownLine = !found.empty() && line <= found.back().last;
			if(isOnShownLine && start == end) return true;
			if(isOnShownLine && found.back().isEmpty()) found.pop_back();
			found.push_back(match);
			return found.size() < most;
		});
		return found;
	}

	// A file whose matches are printed: the lines are cut from its content, and the rows name it as source.
	struct matchedFile {
		const std::string& content;
		const lineViews& lines;
		std::string source;
	};

	void printMatch(const coveredLines& match, const matchedFile& file, long long clip) {
		for(std::size_t index = match.first; index <= match.last; index++) {
			const std::string_view line = file.lines[index];
			const std::size_t lineStart = static_cast<std::size_t>(line.data() - file.content.data());
			const std::size_t from = std::max(match.start, lineStart) - lineStart;
			const std::size_t to = std::min(match.end - lineStart, line.size());
			std::string separator = "-";
			if(index == match.first) separator = ":";
			printLine({file.source, static_cast<long long>(index + 1)}, separator, line,
				clippedLine::aroundSpan(line, from, to, clip));
		}
	}

	// The lines of a block as one text, cut from the content they are views of; joined has them where they end in \r\n.
	std::string_view textOf(const lineViews& lines, const lineBlock& block, std::string& joined) {
		const char* start = lines[block.first].data();
		const char* end = lines[block.last].data() + lines[block.last].size();
		const std::string_view whole(start, static_cast<std::size_t>(end - start));
		if(!text::contains(whole, "\r\n")) return whole;
		joined = text::replace("\r\n", "\n", std::string(whole));
		return joined;
	}
}

int spanningMatches::report(const Strings& bares, const Strings& sources, const std::string& modifiers) {
	orderedMap<std::string, std::string> sourceOf;
	for(std::size_t index = 0; index < bares.size(); index++) sourceOf[bares[index]] = sources[index];
	const Strings& paths = targets.paths();
	bool seeksCarriageReturn = false;
	for(const auto& [bare, source] : sourceOf) {
		if(isCut) break;
		if(sourceOf.size() > 1) ftReport::label("# " + bare + "\n");
		const std::string readable = carriageReturns::readAsNewlines(source);
		if(carriageReturns::areSoughtBy(readable, modifiers)) seeksCarriageReturn = true;
		const std::string pattern = regexTools::delimit(readable, modifiers + "m");
		for(const std::string& path : paths) {
			if(!isCut) printIn(path, pattern);
		}
	}
	if(total == 0) {
		std::string lineEnds;
		if(seeksCarriageReturn) lineEnds = carriageReturns::words(targets);
		if(!lineEnds.empty()) lineEnds.insert(0, "; ");
		return inputSample::noResultInFile("no match for " + text::join(" or ", sourceOf.keys()) + " (multiline)"
			+ patternLimit::clause(unchecked, "file", "files") + lineEnds + targets.decodedWords() + targets.clauses(), paths[0]);
	}
	std::string searched = inOnlyFile(paths);
	if(searched.empty()) searched = " in " + quantity::of(matchedFiles.size(), "file", "files");
	ftReport::verdict(quantity::of(total, "match", "matches") + searched + targets.decodedWords()
		+ ", each shown over the lines it spans" + targets.unmatchedWords());
	if(unchecked > 0) ftReport::note(patternLimit::words(unchecked, "file", "files"));
	if(isCut) noteLimit(limit);
	return FT_OK;
}

void spanningMatches::printIn(const std::string& path, const std::string& pattern) {
	std::string content = text::replace("\r\n", "\n", decodedFile::text(path));
	content.erase(0, content.size() - markedLine::readFor(pattern, content).size());
	const lineViews lines = blockResolver::linesOf(content);
	const std::size_t room = static_cast<std::size_t>(limit - total);
	std::vector<coveredLines> found = matchesIn(content, lines.size(), pattern, room + 1);
	if(regex::lastFailed()) {
		unchecked++;
		return;
	}
	if(found.size() > room) {
		isCut = true;
		found.pop_back();
	}
	if(found.empty()) return;
	const matchedFile file{content, lines, linePlace::sourceAmong(targets.paths(), path)};
	for(const coveredLines& match : found) printMatch(match, file, clip);
	total += static_cast<long long>(found.size());
	matchedFiles.insert(path);
	ftReport::file(path);
}

void enclosingBlocks::print(const Strings& patterns) {
	for(const std::string& path : targets.paths()) {
		if(!isCut) printIn(path, patterns);
	}
}

void enclosingBlocks::writeVerdict(const std::string& patternsCounted) const {
	std::string counted = quantity::of(printed, "block", "blocks");
	// A search the limit cut short does not know how many there are.
	if(filter.filters() && !isCut) {
		counted = std::to_string(printed) + " of " + quantity::of(printed + dropped + unjudged, "block", "blocks");
	}
	ftReport::verdict(patternsCounted + counted + " around the matches" + inOnlyFile(targets.paths()) + filter.words()
		+ targets.decodedWords() + targets.unmatchedWords());
}

bool enclosingBlocks::keeps(const lineViews& lines, const lineBlock& block) {
	if(!filter.filters()) return true;
	std::string joined;
	const lineFilter::verdict judged = filter.judged(textOf(lines, block, joined));
	if(judged == lineFilter::verdict::UNCHECKED) unjudged++;
	if(judged == lineFilter::verdict::LEFT_OUT) dropped++;
	return judged == lineFilter::verdict::KEPT;
}

// One pattern after the other, as lineMatcher does it.
enclosingBlocks::lineMatches enclosingBlocks::matchesIn(const lineViews& lines, const Strings& patterns) {
	const std::size_t lineCount = lines.size();
	lineMatches matches(lineCount, nullptr);
	std::vector<bool> isGivenUp(lineCount, false);
	for(const std::string& pattern : patterns) {
		for(std::size_t index = 0; index < lineCount; index++) {
			if(matches[index] != nullptr) continue;
			if(regex::matches(pattern, markedLine::readFor(pattern, lines[index]))) {
				matches[index] = &pattern;
			} else if(regex::lastFailed()) {
				isGivenUp[index] = true;
			}
		}
	}
	for(std::size_t index = 0; index < lineCount; index++) {
		if(matches[index] == nullptr && isGivenUp[index]) unchecked++;
	}
	return matches;
}

void enclosingBlocks::printIn(const std::string& path, const Strings& patterns) {
	const std::string content = decodedFile::text(path);
	const lineViews lines = blockResolver::linesOf(content);
	const lineMatches matches = matchesIn(lines, patterns);
	std::optional<containingBlocks> blocks;
	// The first and last line of each block turned away: a later match in one may be in a block of its own inside it.
	std::set<std::pair<std::size_t, std::size_t>> turnedAway;
	const std::size_t lineCount = lines.size();
	for(std::size_t index = 0; index < lineCount; index++) {
		if(matches[index] == nullptr) continue;
		if(!blocks) blocks.emplace(lines, fileFormats::of(path, content).blocks());
		const lineBlock block = blocks->around(index);
		if(turnedAway.contains({block.first, block.last})) continue;
		if(!keeps(lines, block)) {
			turnedAway.insert({block.first, block.last});
			continue;
		}
		if(printed == limit) {
			isCut = true;
			return;
		}
		if(printed > 0) ftReport::label("--\n");
		printed++;
		printBlock(path, lines, block, matches);
		// The matches in the rest of the block are shown with it. A block that ends in blank lines ends before them.
		index = std::max(index, block.last);
	}
}

void enclosingBlocks::printBlock(const std::string& path, const lineViews& lines, const lineBlock& block,
	const lineMatches& matches) const {
	const std::string source = linePlace::sourceAmong(targets.paths(), path);
	for(std::size_t index = block.first; index <= block.last; index++) {
		const linePlace place{source, static_cast<long long>(index + 1)};
		if(matches[index] == nullptr) {
			const std::string_view line = encoding::withoutMark(lines[index]);
			printLine(place, "-", line, clippedLine::besideMatch(line, clip));
		} else {
			const std::string_view line = markedLine::readFor(*matches[index], lines[index]);
			printLine(place, ":", line, clippedLine::aroundMatches(line, *matches[index], clip));
		}
	}
	ftReport::file(path);
}

void enclosingBlocks::writeNotes() const {
	if(unchecked > 0) ftReport::note(patternLimit::words(unchecked, "line", "lines"));
	if(unjudged > 0) ftReport::note(patternLimit::words(unjudged, "block", "blocks"));
	if(isCut) noteLimit(limit);
}
