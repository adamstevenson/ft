#include "escapedCharacters.h"

#include "encoding.h"
#include "lineFilter.h"
#include "lineScan.h"
#include "regex.h"
#include "regexTools.h"
#include "searchTargets.h"
#include "shownPath.h"
#include "wording.h"

namespace {
	constexpr std::size_t SHOWN = 5;
	const std::string BY_NUMBER = "~\\\\(?:u([0-9a-fA-F]{4})|[ux]\\{([0-9a-fA-F]{1,6})\\}|x([0-9a-fA-F]{2}))~";

	// The escape itself for a number that is no character.
	std::string characterOf(const regex::match& escape) {
		const std::string digits = escape[1] + escape[2] + escape[3];
		const unsigned long code = std::stoul(digits, nullptr, 16);
		const bool isSurrogate = code >= 0xD800 && code <= 0xDFFF;
		if(isSurrogate || code > 0x10FFFF) return escape[0];
		return encoding::characterFor(static_cast<char32_t>(code));
	}
}

std::string escapedCharacters::decoded(const std::string& written) {
	return text::replace("\\t", "\t", regex::replaceEach(BY_NUMBER, characterOf, written));
}

std::string escapedCharacters::words(const std::string& written, const std::string& modifiers,
	const searchTargets& targets, const lineFilter& filter) {
	const std::string meant = decoded(written);
	if(meant == written) return "";
	const lineMatcher matcher({regexTools::delimit(regex::quoted(meant), modifiers)});
	Strings places;
	for(const std::string& path : targets.paths()) {
		matcher.each(*targets.open(path), [&](long long number, std::string_view line) {
			if(filter.keeps(line)) places.push_back(shownPath::of(path) + ":" + std::to_string(number));
		});
	}
	if(places.empty() && !regex::matches(BY_NUMBER, written)) return "";
	const std::string said = "fixed reads " + written + " as written; the character it names is on ";
	if(places.empty()) return said + "no line";
	return said + quantity::of(places.size(), "line", "lines") + ": "
		+ briefList::of(places, SHOWN);
}
