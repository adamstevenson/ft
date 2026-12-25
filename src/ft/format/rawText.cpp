#include "rawText.h"

#include "text.h"

#include <algorithm>

namespace {
	// The longest mark C++ allows.
	constexpr std::size_t LONGEST_MARK = 16;
	// One more than the longest prefix has.
	constexpr std::size_t PREFIX_LOOK = 3;

	// The word characters right before a place, as many of them as could be a prefix and one more.
	std::string_view prefixAt(std::string_view line, std::size_t at) {
		std::size_t start = at;
		const std::size_t least = at - std::min(at, PREFIX_LOOK);
		while(start > least && text::isWordByte(line[start - 1])) start--;
		return line.substr(start, at - start);
	}

	// [[ or [=[ of Lua, with any number of =, at a place.
	rawText::opening inLongBrackets(std::string_view line, std::size_t at) {
		if(line.substr(at, 1) != "[") return {};
		const std::size_t signs = text::leadingRun(line.substr(at + 1), "=");
		if(line.substr(at + 1 + signs, 1) != "[") return {};
		return {signs + 2, "]" + std::string(signs, '=') + "]"};
	}

	// One whose quote stands between # signs, as many after it as before it. They start at a place.
	rawText::opening betweenSigns(std::string_view line, std::size_t at) {
		const std::size_t signs = text::leadingRun(line.substr(at), "#");
		if(line.substr(at + signs, 1) != "\"") return {};
		return {signs + 1, "\"" + std::string(signs, '#')};
	}
}

rawText::opening rawText::ofCpp(std::string_view line, std::size_t at) {
	if(line.substr(at, 2) != "R\"") return {};
	if(!text::isOneOf(prefixAt(line, at), {"", "u8", "u", "U", "L"})) return {};
	const std::string_view rest = line.substr(at + 2, LONGEST_MARK + 1);
	const std::string_view mark = rest.substr(0, rest.find('('));
	if(mark.size() == rest.size() || mark.find_first_of(" \t\"\\)") != text::npos) return {};
	return {mark.size() + 3, ")" + std::string(mark) + "\""};
}

rawText::opening rawText::ofRust(std::string_view line, std::size_t at) {
	if(line[at] != 'r') return {};
	const opening quoted = betweenSigns(line, at + 1);
	if(quoted.length == 0 || !text::isOneOf(prefixAt(line, at), {"", "b", "c"})) return {};
	return {quoted.length + 1, quoted.end};
}

rawText::opening rawText::ofSwift(std::string_view line, std::size_t at) {
	if(line[at] != '#' || (at > 0 && line[at - 1] == '#')) return {};
	return betweenSigns(line, at);
}

rawText::opening rawText::ofSql(std::string_view line, std::size_t at) {
	if(line[at] != '$' || (at > 0 && (text::isWordByte(line[at - 1]) || line[at - 1] == '$'))) return {};
	std::size_t end = at + 1;
	while(end < line.size() && text::isWordByte(line[end])) end++;
	// $1 is a parameter.
	const bool isMark = end == at + 1 || !text::isDigits(line.substr(at + 1, 1));
	if(line.substr(end, 1) != "$" || !isMark) return {};
	return {end + 1 - at, std::string(line.substr(at, end + 1 - at))};
}

rawText::opening rawText::ofLua(std::string_view line, std::size_t at) {
	if(line.substr(at, 2) != "--") return inLongBrackets(line, at);
	const opening comment = inLongBrackets(line, at + 2);
	if(comment.length == 0) return {line.size() - at};
	return {comment.length + 2, comment.end};
}

rawText::opening rawText::ofMarkup(std::string_view line, std::size_t at) {
	const std::string_view opened = "<!--";
	if(!line.substr(at).starts_with(opened)) return {};
	return {opened.size(), "-->"};
}
