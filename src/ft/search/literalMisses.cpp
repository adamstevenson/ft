#include "literalMisses.h"

#include "patternLiteral.h"
#include "regex.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr std::size_t LEAST_LITERAL = 3;
	constexpr long long LEAST_LINES = 3;
	// The near misses must come to this share of the matching lines, in percent, to be worth a line.
	constexpr long long LEAST_PERCENT = 10;
	// One side of a | whose literal is on more lines than these, and than so many times those it matches, asks for one of
	// many: function\s+name.
	constexpr long long MOST_OF_A_SIDE = 10;
	constexpr long long MOST_TIMES_MATCHED = 3;
	// Bytes of the first near miss shown, from the literal on.
	constexpr std::size_t EXCERPT = 60;
	// What stands before the literal is shown when it is no longer than this: it is often why the line did not match.
	constexpr std::size_t LEAD = 40;
	// Bytes of other scripts count as letters.
	const std::string OUTSIDE_NAME = "~^[^\\w\\x80-\\xFF]+|[^\\w\\x80-\\xFF]+$~";
	const std::string AMOUNT = "~^\\s*[=:]?\\s*(\\d+(?:\\.\\d+)?)\\s?(ns|us|µs|ms|s|sec|min|h)\\b~u";

	double millisecondsIn(std::string_view unit) {
		if(unit == "ns") return 0.000001;
		if(unit == "us" || unit == "µs") return 0.001;
		if(unit == "ms") return 1;
		if(unit == "min") return 60000;
		if(unit == "h") return 3600000;
		return 1000;
	}

	// "// charge took 0.47s", or "… took 0.47s" on a line that holds the literal further on, cut after EXCERPT bytes.
	std::string excerpt(std::string_view line, std::size_t at) {
		const std::size_t lineStart = std::min(at, line.find_first_not_of(text::whitespace));
		std::size_t end = line.size();
		if(at + EXCERPT < end) end = utf8Text::charStart(line, at + EXCERPT);
		std::string shown;
		if(at - lineStart <= LEAD) {
			shown = line.substr(lineStart, end - lineStart);
		} else {
			shown = "… " + std::string(line.substr(at, end - at));
		}
		if(end < line.size()) shown += "…";
		return shown;
	}

	bool isWordAt(std::string_view line, std::size_t at, std::size_t length) {
		const std::size_t end = at + length;
		if(at > 0 && text::isWordByte(line[at - 1])) return false;
		return end >= line.size() || !text::isWordByte(line[end]);
	}

	bool equalInAnyCase(char left, char right) {
		return left == right || ((left ^ right) == 0x20 && ((left | 0x20) >= 'a' && (left | 0x20) <= 'z'));
	}
}

std::string linePlace::sourceAmong(const Strings& paths, const std::string& path) {
	if(paths.size() == 1) return "";
	return shownPath::of(path);
}

std::string linePlace::text() const {
	if(source.empty()) return std::to_string(number);
	return std::string(source) + ":" + std::to_string(number);
}

std::string linePlace::lead(const std::string& separator) const {
	const std::string numbered = std::to_string(number) + separator;
	if(source.empty()) return numbered;
	return std::string(source) + separator + numbered;
}

keptPlace keptPlace::after(long long linesBefore) const {
	keptPlace moved = *this;
	moved.number += linesBefore;
	return moved;
}

void durationsAfter::add(std::string_view after, const linePlace& place) {
	if(!regex::find(AMOUNT, after, groups)) return;
	const std::string_view unit = groups[2];
	const double milliseconds = text::toReal(groups[1]) * millisecondsIn(unit);
	const bool isFirst = units.empty();
	units[std::string(unit)] = true;
	if(!isFirst && milliseconds <= largest.milliseconds && milliseconds >= smallest.milliseconds) return;
	compare({milliseconds, std::string(groups[1]) + std::string(unit), keptPlace(place)}, isFirst);
}

void durationsAfter::join(const durationsAfter& later, long long linesBefore) {
	if(later.units.empty()) return;
	const bool isFirst = units.empty();
	for(const auto& [unit, isMet] : later.units) units[unit] = isMet;
	compare({later.largest.milliseconds, later.largest.written, later.largest.place.after(linesBefore)}, isFirst);
	compare({later.smallest.milliseconds, later.smallest.written, later.smallest.place.after(linesBefore)}, false);
}

void durationsAfter::compare(const amount& candidate, bool isFirst) {
	if(isFirst || candidate.milliseconds > largest.milliseconds) largest = candidate;
	if(isFirst || candidate.milliseconds < smallest.milliseconds) smallest = candidate;
}

std::string durationsAfter::words() const {
	if(units.size() < 2) return "";
	return "; the duration after \"" + literal + "\" is written in " + std::to_string(units.size()) + " units ("
		+ text::join(", ", units.keys()) + "): in ms the largest is " + described(largest)
			+ " and the smallest " + described(smallest);
}

std::string durationsAfter::described(const amount& amount) {
	const std::string milliseconds = text::trimRight(text::trimRight(text::format("%.3f", amount.milliseconds), "0"), ".");
	return milliseconds + " (" + amount.written + ", " + amount.place.text() + ")";
}

literalMisses::literalMisses(const std::string& pattern, const std::string& modifiers) {
	const std::string longest = patternLiteral::longest(pattern);
	if(longest.size() < LEAST_LITERAL) return;
	literal = longest;
	foldCase = text::contains(modifiers, "i") || text::startsWith(pattern, "(?i)");
	durations = durationsAfter(literal);
}

void literalMisses::narrowToName() {
	literal = regex::replace(OUTSIDE_NAME, "", literal);
	if(literal.size() < LEAST_LITERAL) literal = "";
	isWholeWord = true;
	durations = durationsAfter(literal);
}

std::string literalMisses::sharedWith(const std::string& needle) const {
	if(isOnLinesWith(needle)) return needle;
	if(!foldCase && text::contains(needle, literal)) return literal;
	return "";
}

void literalMisses::observe(std::string_view line, const linePlace& place) {
	const std::size_t at = position(line);
	if(at != text::npos) durations.add(line.substr(at + literal.size()), place);
}

void literalMisses::add(std::string_view line, const linePlace& place) {
	count++;
	if(count > 1) return;
	example = excerpt(line, position(line));
	examplePlace = keptPlace(place);
}

void literalMisses::join(const literalMisses& later, long long linesBefore) {
	if(count == 0 && later.count > 0) {
		example = later.example;
		examplePlace = later.examplePlace.after(linesBefore);
	}
	count += later.count;
	durations.join(later.durations, linesBefore);
}

std::string literalMisses::exampleKey() const {
	if(count == 0) return "";
	return examplePlace.text();
}

bool literalMisses::matters(long long matched) const {
	return count >= LEAST_LINES && count * 100 >= matched * LEAST_PERCENT;
}

std::string literalMisses::words(long long matched, const std::string& where) const {
	if(!matters(matched)) return "";
	std::string lines = quantity::of(count, "line holds", "lines hold");
	if(matched > 0) lines = quantity::of(count, "more line holds", "more lines hold");
	return lines + " \"" + literal + "\" but not the whole pattern, e.g. " + where + " \"" + example
		+ "\"; widen the pattern to take them" + durations.words();
}

std::string literalMisses::clause(const std::string& where) const {
	const std::string said = words(0, where);
	if(said.empty()) return "";
	return "; " + said;
}

std::string literalMisses::sideWords(const std::string& side, long long matched) const {
	if(count == 0 || count > std::max(MOST_OF_A_SIDE, matched * MOST_TIMES_MATCHED)) return "";
	std::string lines = quantity::of(count, "line holds", "lines hold");
	if(matched > 0) lines = quantity::of(count, "more line holds", "more lines hold");
	return lines + " \"" + literal + "\" but not " + side + ", e.g. " + exampleKey() + " \"" + example + "\"";
}

std::size_t literalMisses::position(std::string_view line) const {
	std::size_t at = positionFrom(line, 0);
	while(isWholeWord && at != text::npos && !isWordAt(line, at, literal.size())) at = positionFrom(line, at + 1);
	return at;
}

std::size_t literalMisses::positionFrom(std::string_view line, std::size_t start) const {
	if(!foldCase) return line.find(literal, start);
	const auto from = line.begin() + static_cast<std::ptrdiff_t>(start);
	const auto found = std::search(from, line.end(), literal.begin(), literal.end(), equalInAnyCase);
	if(found == line.end()) return text::npos;
	return static_cast<std::size_t>(found - line.begin());
}
