#include "joinedBlocks.h"

#include "text.h"
#include "wording.h"

namespace {
	constexpr std::string_view BLANK_BELOW = "\n\n";
	constexpr std::size_t LINE_CLIP = 40;

	std::string quotedLine(std::string_view line) {
		return "'" + utf8Text::clipped(text::trim(line), LINE_CLIP) + "'";
	}
}

std::string joinedBlocks::words(const std::string& content, const textEdit& edit) {
	const std::string_view whole = content;
	const std::string_view removed = whole.substr(edit.offset, edit.length);
	const std::string_view above = whole.substr(0, edit.offset);
	const std::string_view below = whole.substr(edit.end());
	if(!removed.starts_with('\n') || !removed.ends_with(BLANK_BELOW) || text::trim(removed).empty()) return "";
	if(!above.ends_with('\n') || above.ends_with(BLANK_BELOW) || below.empty() || below.starts_with('\n')) return "";
	const std::string_view lineAbove = above.substr(0, above.size() - 1);
	return "it took out the blank lines on both sides of the text, so " + quotedLine(lineAbove.substr(lineAbove.rfind('\n') + 1))
		+ " and " + quotedLine(below.substr(0, below.find('\n'))) + " now touch; if one blank line should part them, put it back";
}
