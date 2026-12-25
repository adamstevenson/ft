#include "doubledJoin.h"

#include "text.h"
#include "wording.h"

#include <algorithm>

namespace {
	// The longest doubled text looked for; a longer one is no slip at an anchor's end.
	constexpr std::size_t LONGEST = 40;
	// How much of the line is shown on each side of the join.
	constexpr std::size_t SHOWN_BESIDE = 200;

	// The longest text that ends the replacement and starts the rest of the line but does not end the anchor; ''
	// when there is none, or when it is only whitespace.
	std::string doubledText(std::string_view anchor, std::string_view replacement, std::string_view restOfLine) {
		for(std::size_t size = std::min({LONGEST, restOfLine.size(), replacement.size()}); size > 0; size--) {
			const std::string_view doubled = restOfLine.substr(0, size);
			if(!text::endsWith(replacement, doubled) || text::endsWith(anchor, doubled)) continue;
			if(text::trim(doubled).empty()) return "";
			return std::string(doubled);
		}
		return "";
	}

	// What a text holds of the line it starts in, no more than so many bytes: the line may be the whole file, and this
	// is asked for each of thousands of edits.
	std::string_view lineStart(std::string_view text, std::size_t most) {
		const std::string_view near = text.substr(0, most);
		return near.substr(0, near.find('\n'));
	}

	// The end of a text's last line.
	std::string shownEnd(std::string_view text) {
		const std::size_t from = text.size() - std::min(text.size(), SHOWN_BESIDE);
		const std::size_t newline = text.substr(from).rfind('\n');
		if(newline != text::npos) return std::string(text.substr(from + newline + 1));
		if(from == 0 || text[from - 1] == '\n') return std::string(text.substr(from));
		return "…" + std::string(text.substr(utf8Text::charStart(text, from)));
	}

	// The written line up to where the rest of the old line resumes: the replacement's last line, or, for a
	// replacement without a line break, the old line's start before the anchor and then the replacement.
	std::string lineHead(std::string_view before, const std::string& replacement) {
		if(text::contains(replacement, "\n")) return shownEnd(replacement);
		return shownEnd(before) + replacement;
	}
}

std::string doubledJoin::words(const std::string& content, const textEdit& edit) {
	const std::string_view whole = content;
	const std::string_view after = whole.substr(edit.end());
	const std::string doubled = doubledText(whole.substr(edit.offset, edit.length), edit.replacement,
		lineStart(after, LONGEST));
	if(doubled.empty()) return "";
	const std::string line = text::trim(lineHead(whole.substr(0, edit.offset), edit.replacement)
		+ utf8Text::clipped(lineStart(after, SHOWN_BESIDE + 1), SHOWN_BESIDE));
	return "the replacement ends with '" + doubled + "' and the file already had '" + doubled
		+ "' right after the anchor, so the line now reads: "
		+ line + " — if '" + doubled + "' was meant once, end the anchor after it too";
}
