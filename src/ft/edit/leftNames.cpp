#include "leftNames.h"

#include "lineScan.h"
#include "regex.h"
#include "wording.h"

#include <algorithm>
#include <iterator>
#include <optional>

namespace {
	// A name on more lines than this is one the edit was never meant to change everywhere.
	constexpr std::size_t MOST_LINES = 5;
	// Each name costs a pass over the file.
	constexpr std::size_t MOST_NAMES = 8;
	const std::string NAME = "~[A-Za-z_]\\w{3,}~";

	std::string wholeWord(const std::string& name) {
		return "~(?<!\\w)" + name + "(?!\\w)~";
	}

	std::set<std::string> namesIn(const std::string& text) {
		std::set<std::string> names;
		for(const regex::match& match : regex::all(NAME, text)) names.insert(match[0]);
		return names;
	}

	// The one name that is among these and not among the others, nothing for none or several.
	std::optional<std::string> onlyIn(const std::set<std::string>& names, const std::set<std::string>& others) {
		std::optional<std::string> found;
		for(const std::string& name : names) {
			if(others.contains(name)) continue;
			if(found) return std::nullopt;
			found = name;
		}
		return found;
	}
}

std::vector<leftNames::namedLine> leftNames::linesWith(const std::string& name, const std::string& text) {
	std::vector<namedLine> lines;
	lineMatcher({wholeWord(name)}).each(text, [&](long long number, std::string_view line) {
		lines.push_back({std::to_string(number), text::trim(line)});
	});
	return lines;
}

Strings leftNames::linesKeeping(const std::string& name, const std::string& original, const std::string& updated) {
	const lineMatcher named({wholeWord(name)});
	std::set<std::string> originalLines;
	named.each(original, [&](long long, std::string_view line) { originalLines.emplace(line); });
	Strings lines;
	named.each(updated, [&](long long number, std::string_view line) {
		if(originalLines.contains(std::string(line))) lines.push_back(std::to_string(number));
	});
	return lines;
}

void leftNames::add(const std::string& anchor, const std::string& replacement, std::size_t number) {
	const std::set<std::string> anchorNames = namesIn(anchor);
	const std::set<std::string> newNames = namesIn(replacement);
	std::ranges::set_difference(newNames, anchorNames, std::inserter(putIn, putIn.end()));
	if(renamings.size() == MOST_NAMES) return;
	const std::optional<std::string> before = onlyIn(anchorNames, newNames);
	if(!before || renamings.has(*before)) return;
	const std::optional<std::string> after = onlyIn(newNames, anchorNames);
	if(!after || regex::replace(wholeWord(*before), *after, anchor) != replacement) return;
	renamings[*before] = {*after, number};
}

Strings leftNames::wordsFor(const std::string& original, const std::string& updated) const {
	Strings words;
	for(const auto& [before, after] : renamings) {
		if(putIn.contains(before)) continue;
		const Strings lines = linesKeeping(before, original, updated);
		if(lines.empty() || lines.size() > MOST_LINES) continue;
		std::string where = "line ";
		if(lines.size() > 1) where = "lines ";
		words.push_back("edit #" + std::to_string(after.number) + " put " + after.name + " in place of " + before
			+ ", which still stands on " + where + briefList::joined(lines)
			+ "; if the task means every one, that is still to do");
	}
	return words;
}
