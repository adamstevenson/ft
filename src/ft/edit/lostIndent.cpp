#include "lostIndent.h"

#include "lineIndent.h"
#include "text.h"
#include "wording.h"

#include <optional>

namespace {
	constexpr std::string_view BLANKS = lineIndent::BLANKS;
	constexpr std::size_t LINE_CLIP = 40;

	// Whether the replacement goes on with the line that the anchor starts with, so that nothing pushed it down.
	bool keepsFirstLine(std::string_view content, const textEdit& edit, std::string_view start) {
		const std::string_view below = content.substr(edit.offset + start.size());
		const bool isToLineEnd = below.empty() || below[0] == '\n';
		const std::string_view replacement = edit.replacement;
		return isToLineEnd && replacement.substr(0, replacement.find('\n')) == start;
	}

	// The indentation of the first line below the replacement's first that starts with the text.
	std::optional<std::string_view> indentOfLaterLine(std::string_view replacement, std::string_view start) {
		std::size_t lineEnd = replacement.find('\n');
		while(lineEnd != std::string_view::npos) {
			const std::string_view line = replacement.substr(lineEnd + 1);
			const std::size_t indent = text::leadingRun(line, BLANKS);
			if(line.substr(indent).starts_with(start)) return line.substr(0, indent);
			lineEnd = replacement.find('\n', lineEnd + 1);
		}
		return std::nullopt;
	}
}

std::string lostIndent::words(const std::string& content, const textEdit& edit) {
	const std::optional<std::string_view> had = lineIndent::before(content, edit.offset);
	if(!had || had->empty()) return "";
	const std::string_view anchor = std::string_view(content).substr(edit.offset, edit.length);
	const std::string_view start = anchor.substr(0, anchor.find('\n'));
	if(start.empty() || text::leadingRun(start, BLANKS) > 0 || keepsFirstLine(content, edit, start)) return "";
	const std::optional<std::string_view> has = indentOfLaterLine(edit.replacement, start);
	if(!has || has->size() >= had->size() || !had->starts_with(*has)) return "";
	return "the line '" + utf8Text::clipped(start, LINE_CLIP) + "' had " + std::to_string(had->size())
		+ " characters of indentation and now has " + std::to_string(has->size())
		+ ": the anchor began after the indentation, so only the replacement's first line keeps it, and every later line"
		" needs its own in full";
}
