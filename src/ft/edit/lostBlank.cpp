#include "lostBlank.h"

#include "text.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr std::string_view BLANK_LINE = "\n\n";
	constexpr std::size_t LINE_CLIP = 40;

	// Whether a blank line parts two texts where they meet.
	bool isParted(std::string_view first, std::string_view second) {
		const std::string_view tail = first.substr(first.size() - std::min(first.size(), BLANK_LINE.size()));
		return text::contains(std::string(tail) + std::string(second.substr(0, BLANK_LINE.size())), BLANK_LINE);
	}

	std::string touching(std::string_view above, std::string_view below) {
		const std::string_view written = text::trimmed(above);
		const std::string_view next = text::trimmed(below);
		if(written.empty() || next.empty()) return "";
		const std::string last = text::trim(written.substr(written.rfind('\n') + 1));
		const std::string first = text::trim(next.substr(0, next.find('\n')));
		return "it took out the blank line between '" + utf8Text::clipped(last, LINE_CLIP) + "' and '"
			+ utf8Text::clipped(first, LINE_CLIP) + "'; if one should part them, put it back";
	}
}

std::string lostBlank::words(const std::string& content, const textEdit& edit) {
	if(text::trimmed(edit.replacement).empty()) return "";
	const std::string_view whole = content;
	const std::string_view before = whole.substr(0, edit.offset);
	const std::string_view after = whole.substr(edit.end());
	const std::string_view removed = whole.substr(edit.offset, edit.length);
	const std::string_view replacement = edit.replacement;
	const auto blankLines = [&](std::string_view middle) {
		const std::string_view lineEnd = before.substr(before.size() - std::min<std::size_t>(before.size(), 1));
		return text::countOf(std::string(lineEnd) + std::string(middle) + std::string(after.substr(0, 1)), BLANK_LINE);
	};
	if(blankLines(replacement) >= blankLines(removed)) return "";
	if(isParted(removed, after) && !isParted(replacement, after)) return touching(replacement, after);
	if(isParted(before, removed) && !isParted(before, replacement)) return touching(before, replacement);
	return "";
}
