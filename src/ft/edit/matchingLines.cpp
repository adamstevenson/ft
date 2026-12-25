#include "matchingLines.h"

#include "anchorResolver.h"
#include "fail.h"
#include "regexTools.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr std::size_t TEXT_CLIP = 80;
	const std::string WORD = "~\\w+~";

	struct matchedLine {
		long long number;
		textEdit edit;
		std::string_view line;
		std::string_view match;
	};

	std::vector<matchedLine> linesMatching(const std::string& content, const std::string& bare) {
		const std::string pattern = regexTools::delimit(bare);
		std::vector<matchedLine> found;
		std::vector<std::string_view> groups;
		long long number = 0;
		std::size_t offset = 0;
		while(offset < content.size() || (offset == 0 && content.empty())) {
			const std::size_t lineEnd = std::min(content.find('\n', offset), content.size());
			std::string_view line = std::string_view(content).substr(offset, lineEnd - offset);
			if(text::endsWith(line, "\r")) line.remove_suffix(1);
			number++;
			const bool isMatch = regex::find(pattern, line, groups);
			if(regex::lastFailed()) fail("regex engine failed on /" + bare + "/");
			if(isMatch) found.push_back({number, {offset, lineEnd - offset, ""}, line, groups[0]});
			offset = lineEnd + 1;
		}
		return found;
	}

	// The one a hint names, or the only one there is.
	matchedLine chosen(const std::vector<matchedLine>& found, const std::string& bare,
		const std::optional<lineHint>& hint) {
		const std::string what = "regex /" + bare + "/ matched";
		if(hint) {
			std::vector<long long> numbers;
			for(const matchedLine& matched : found) numbers.push_back(matched.number);
			return found[anchorResolver::pick(numbers, *hint, what)];
		}
		if(found.size() == 1) return found[0];
		fail(what + " " + std::to_string(found.size())
			+ " lines — add 'all', pin one by its line with hint, or narrow the pattern", FT_NO_MATCH);
	}

	bool holdsWord(const std::string& text, const std::string& word) {
		return regex::matches("~(?<!\\w)" + regex::quoted(word) + "(?!\\w)~", text);
	}

	// Whether the replacement was written with the rest of the line in view: it has a word of it, or all its signs when it
	// has no words.
	bool keepsSome(const std::string& before, const std::string& after, const std::string& replacement) {
		const std::vector<regex::match> words = regex::all(WORD, before + " " + after);
		if(words.empty()) return text::contains(replacement, before) && text::contains(replacement, after);
		return std::ranges::any_of(words, [&](const regex::match& word) { return holdsWord(replacement, word[0]); });
	}

	void refuseLoss(const matchedLine& matched, const std::string& bare, const std::string& replacement) {
		const std::size_t start = static_cast<std::size_t>(matched.match.data() - matched.line.data());
		const std::string before = text::trim(matched.line.substr(0, start));
		const std::string after = text::trim(matched.line.substr(start + matched.match.size()));
		if((before.empty() && after.empty()) || keepsSome(before, after, replacement)) return;
		Strings lost;
		for(const std::string& part : {before, after}) {
			if(!part.empty()) lost.push_back("'" + utf8Text::clipped(part, TEXT_CLIP) + "'");
		}
		fail("regex /" + bare + "/ matched only '" + utf8Text::clipped(matched.match, TEXT_CLIP) + "' of L"
			+ std::to_string(matched.number) + ", but 'with' is the whole new line, so " + text::join(" and ", lost)
			+ " would be lost. Give the whole new line; if the rest is to go, let the pattern cover the line, as ^.*$ does."
			+ toolMentions::advice(" ft_replace changes a part of a line"), FT_NO_MATCH);
	}
}

std::vector<textEdit> matchingLines::editsOf(const std::string& content, const batchSegment& segment,
	const std::string& replacement, const std::optional<lineHint>& hint) {
	std::vector<matchedLine> found = linesMatching(content, segment.text);
	if(found.empty()) fail("regex /" + segment.text + "/ matched no line", FT_NO_MATCH);
	if(!segment.takesEveryMatch) found = {chosen(found, segment.text, hint)};
	const bool isDeletion = segment.directive == "delete";
	// The line keeps its own line break, so one at the end of the replacement stands for that.
	std::string newLine = replacement;
	if(newLine.ends_with('\n')) newLine.pop_back();
	std::vector<textEdit> edits;
	for(const matchedLine& matched : found) {
		if(!isDeletion) refuseLoss(matched, segment.text, replacement);
		textEdit edit = matched.edit;
		edit.replacement = newLine;
		edit.isDeletion = isDeletion;
		if(isDeletion && edit.end() < content.size() && content[edit.end()] == '\n') edit.length++;
		edits.push_back(edit);
	}
	return edits;
}
