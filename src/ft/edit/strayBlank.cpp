#include "strayBlank.h"

#include "lineIndent.h"
#include "text.h"
#include "wording.h"

#include <algorithm>
#include <optional>
#include <unordered_map>

namespace {
	constexpr std::string_view BLANKS = lineIndent::BLANKS;
	constexpr std::size_t LINE_CLIP = 40;

	// The indentation of each line by its text; nothing for a text that stands on several lines.
	using indents = std::unordered_map<std::string, std::optional<std::string>>;

	indents indentsOf(const std::string& text, bool startsLine) {
		indents found;
		bool isWhole = startsLine;
		for(const std::string& line : text::split("\n", text)) {
			const std::size_t indent = text::leadingRun(line, BLANKS);
			const std::string rest = text::trimRight(line.substr(indent), "\r");
			if(isWhole && !rest.empty()) {
				const auto [place, isNew] = found.try_emplace(rest, line.substr(0, indent));
				if(!isNew) place->second.reset();
			}
			isWhole = true;
		}
		return found;
	}

	// Whether taking one space out of the longer indentation gives the shorter.
	bool differByOneSpace(const std::string& one, const std::string& other) {
		if(one.size() < other.size()) return differByOneSpace(other, one);
		if(one.size() != other.size() + 1) return false;
		const std::size_t at = static_cast<std::size_t>(std::mismatch(other.begin(), other.end(), one.begin()).first - other.begin());
		return one[at] == ' ' && one.compare(at + 1, std::string::npos, other, at, std::string::npos) == 0;
	}
}

// Measured: Sonnet 5 kept a line indented by eight spaces and a tab, and typed it again with seven.
std::string strayBlank::words(const std::string& content, const textEdit& edit) {
	const bool startsLine = edit.offset == 0 || content[edit.offset - 1] == '\n';
	const indents before = indentsOf(content.substr(edit.offset, edit.length), startsLine);
	std::string words;
	for(const auto& [line, indent] : indentsOf(edit.replacement, startsLine)) {
		const auto had = before.find(line);
		if(had == before.end() || !had->second || !indent || !differByOneSpace(*had->second, *indent)) continue;
		if(!words.empty()) return "";
		words = "'" + utf8Text::clipped(line, LINE_CLIP) + "' had " + std::to_string(had->second->size())
			+ " characters of indentation and is written with " + std::to_string(indent->size())
			+ ", one space off; put it back unless the task asks for it";
	}
	return words;
}
