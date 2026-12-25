#include "fileHabit.h"

#include "text.h"
#include "wording.h"

namespace {
	constexpr std::size_t LINE_CLIP = 200;

	std::string_view lineAt(std::string_view text, std::size_t place) {
		const std::size_t start = text.substr(0, place).rfind('\n') + 1;
		return text.substr(start, text.find('\n', place) - start);
	}
}

std::string habitBreak::words(std::string_view text, std::size_t place) const {
	const std::string_view line = lineAt(text, place);
	if(!text::contains(line, stray)) return "";
	std::string often = std::to_string(uses) + " times";
	if(uses == 1) often = "once";
	std::string more;
	if(strayUses > 1) more = " (and " + std::to_string(strayUses - 1) + " more in this edit)";
	return "it writes '" + stray + "' where this file has '" + usual + "' " + often + " and never '" + stray
		+ "'; unless the task asks for the other, write it the file's way" + more + ": "
		+ utf8Text::clipped(text::trim(text::replace(stray, usual, line)), LINE_CLIP);
}

fileHabit::fileHabit(const std::string& usual, long long leastUses) : usual(usual), leastUses(leastUses) {}

std::optional<habitBreak> fileHabit::brokenBy(const std::string& stray, const std::string& file,
	const std::string& written) const {
	// The written text first: the whole file is only read when it brings one in.
	const std::size_t at = written.find(stray);
	if(at == text::npos || text::contains(file, stray)) return std::nullopt;
	const long long uses = text::countOf(file, usual);
	if(uses < leastUses) return std::nullopt;
	return habitBreak{usual, stray, uses, text::countOf(written, stray), at};
}
