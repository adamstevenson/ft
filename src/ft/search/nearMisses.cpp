#include "nearMisses.h"

#include "patternLiteral.h"
#include "regex.h"

#include <algorithm>

namespace {
	// Where a line or a word starts or ends, which a pattern asks for on purpose.
	const std::string BOUNDS = "~^\\^(?:\\\\s[*+])?|\\\\b|\\$$~";

	const std::string CALL = "~^(?:\\\\b)?\\w+(?:\\\\s[*])?\\\\\\($~";

	// Whether every line that holds the side's text is one it asks for, or is left out on purpose.
	bool isTextAlone(const std::string& side) {
		return patternLiteral::isPlain(regex::replace(BOUNDS, "", side));
	}
}

nearMisses::nearMisses(const std::string& pattern, const std::string& modifiers) {
	const Strings patterns = patternLiteral::alternatives(pattern);
	isWhole = patterns.size() == 1 && !regex::matches(CALL, pattern);
	std::string sideModifiers = modifiers;
	if(text::startsWith(pattern, "(?i)")) sideModifiers += "i";
	for(const std::string& one : patterns) {
		if(!isWhole && isTextAlone(one)) continue;
		literalMisses misses(one, sideModifiers);
		if(!isWhole) misses.narrowToName();
		if(misses.watches()) sides.push_back({one, misses});
	}
}

bool nearMisses::isOnLinesWith(const std::string& needle) const {
	return std::ranges::all_of(sides, [&](const side& side) { return side.misses.isOnLinesWith(needle); });
}

std::string nearMisses::sharedNeedle(const std::string& needle) const {
	if(isOnLinesWith(needle)) return needle;
	if(sides.size() > 1) return "";
	return sides[0].misses.sharedWith(needle);
}

bool nearMisses::holdsLiteral(std::string_view line) const {
	return std::ranges::any_of(sides, [&](const side& side) { return side.misses.holdsLiteral(line); });
}

void nearMisses::note(std::string_view line, const linePlace& place, bool isMatched) {
	for(side& side : sides) {
		if(!side.misses.holdsLiteral(line)) continue;
		side.misses.observe(line, place);
		if(isMatched) {
			side.matched++;
		} else {
			side.misses.add(line, place);
		}
	}
}

void nearMisses::join(const nearMisses& later, long long linesBefore) {
	const std::size_t sideCount = sides.size();
	for(std::size_t index = 0; index < sideCount; index++) {
		sides[index].misses.join(later.sides[index].misses, linesBefore);
		sides[index].matched += later.sides[index].matched;
	}
}

std::string nearMisses::words(long long matched) const {
	if(sides.empty()) return "";
	if(isWhole) return sides[0].misses.words(matched, sides[0].misses.exampleKey());
	Strings parts;
	for(const side& side : sides) {
		const std::string said = side.misses.sideWords(side.pattern, side.matched);
		if(!said.empty()) parts.push_back(said);
	}
	if(parts.empty()) return "";
	return text::join(", ", parts) + "; widen the pattern to take them";
}
