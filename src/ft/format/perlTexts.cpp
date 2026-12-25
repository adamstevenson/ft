#include "perlTexts.h"

#include "regex.h"
#include "text.h"

#include <algorithm>

namespace {
	// A longer text on one line is read as code, so that a line full of openings is not searched to its end for each.
	constexpr std::size_t LONGEST_TEXT = 2000;
	constexpr std::string_view OPENING_BRACKETS = "([{<";
	constexpr std::string_view CLOSING_BRACKETS = ")]}>";
	// What follows a word such as y that names something: a key, an argument, a constant.
	constexpr std::string_view AFTER_NAME = ",;=)]}>";
	// What may stand between spaces and still open a text.
	constexpr std::string_view AFTER_SPACES = "([{/";
	// What makes the word after it a name: a variable, a method, a file test, a declaration.
	const std::string BEFORE_NAME = "~(?:[\\w$@%&-]|->|::|\\b(?:sub|package)\\s+)$~";
	const std::string BINDING = "~[=!]\\x7E\\s*$~";
	// Enough for what these two look for.
	constexpr std::size_t LOOKED_BACK = 12;

	// The place of what closes the text that a delimiter opens, text::npos for none.
	std::size_t closingOf(std::string_view line, std::size_t at) {
		const char opening = line[at];
		char closing = opening;
		const std::size_t bracket = OPENING_BRACKETS.find(opening);
		if(bracket != text::npos) closing = CLOSING_BRACKETS[bracket];
		std::size_t open = 0;
		const std::size_t end = std::min(line.size(), at + LONGEST_TEXT);
		for(std::size_t place = at + 1; place < end; place++) {
			if(line[place] == '\\') {
				place++;
			} else if(line[place] == closing) {
				if(open == 0) return place;
				open--;
			} else if(line[place] == opening) {
				open++;
			}
		}
		return text::npos;
	}

	std::size_t pastSpaces(std::string_view line, std::size_t at) {
		return at + text::leadingRun(line.substr(at), " \t");
	}

	// The word at a place, no longer than one that opens a text and one character more.
	std::string_view wordAt(std::string_view line, std::size_t at) {
		constexpr std::size_t LOOKED_AT = 3;
		const std::size_t end = std::min(line.size(), at + LOOKED_AT);
		std::size_t past = at;
		while(past < end && text::isWordByte(line[past])) past++;
		return line.substr(at, past - at);
	}

	// The delimiter after the word of a text, text::npos when the word stands for something else.
	std::size_t delimiterAfter(std::string_view line, std::size_t at, std::size_t wordEnd) {
		const std::size_t start = at - std::min(at, LOOKED_BACK);
		const std::string_view before = line.substr(start, at - start);
		if(regex::matches(BEFORE_NAME, before)) return text::npos;
		const std::size_t delimiter = pastSpaces(line, wordEnd);
		if(delimiter >= line.size() || text::isWordByte(line[delimiter])) return text::npos;
		if(delimiter > wordEnd && AFTER_SPACES.find(line[delimiter]) == text::npos) return text::npos;
		if(AFTER_NAME.find(line[delimiter]) != text::npos && !regex::matches(BINDING, before)) return text::npos;
		return delimiter;
	}

	// The end of the second part of s/.../.../, whose first ends at a place. One in brackets may go on below the line:
	// then the first part ends the text.
	std::size_t closingOfSecond(std::string_view line, std::size_t firstEnd) {
		if(CLOSING_BRACKETS.find(line[firstEnd]) == text::npos) return closingOf(line, firstEnd);
		const std::size_t opening = pastSpaces(line, firstEnd + 1);
		if(opening >= line.size()) return firstEnd;
		const std::size_t closing = closingOf(line, opening);
		if(closing == text::npos) return firstEnd;
		return closing;
	}
}

std::size_t perlTexts::lastOfPattern(std::string_view line, std::size_t at) {
	const std::size_t closing = closingOf(line, at);
	if(closing == text::npos) return at;
	return closing;
}

std::size_t perlTexts::lastOfQuoted(std::string_view line, std::size_t at) {
	if(!text::contains("qmsty", line.substr(at, 1))) return at;
	const std::string_view word = wordAt(line, at);
	const bool hasTwoParts = word == "s" || word == "tr" || word == "y";
	if(!hasTwoParts && !text::isOneOf(word, {"q", "qq", "qw", "qr", "m"})) return at;
	const std::size_t delimiter = delimiterAfter(line, at, at + word.size());
	if(delimiter == text::npos) return at;
	std::size_t last = closingOf(line, delimiter);
	if(last != text::npos && hasTwoParts) last = closingOfSecond(line, last);
	if(last == text::npos) return at;
	return last;
}
