#include "perlTexts.h"

#include "regex.h"
#include "text.h"

#include <algorithm>
#include <utility>

namespace {
	using perlTexts::reading;

	// None stands so deep. Past that many all readings of a text are alike again, and one goes on for all.
	constexpr std::size_t MOST_NESTED = 15;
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

	reading openedBy(char opening) {
		const std::size_t bracket = OPENING_BRACKETS.find(opening);
		if(bracket == text::npos) return {opening, opening};
		return {opening, CLOSING_BRACKETS[bracket]};
	}

	// Past the mark that closes a part. A mark that is no bracket ends the first part and opens the second.
	void closePart(reading& text) {
		const bool hasSecond = std::exchange(text.hasSecond, false);
		if(!hasSecond) {
			text = {};
		} else if(text.opening != text.closing) {
			text = {.hasSecond = true};
		}
	}

	bool startsComment(std::string_view line, std::size_t at) {
		return line[at] == '#' && (at == 0 || line[at - 1] == ' ' || line[at - 1] == '\t');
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

	// Whether the mark after the word is the first comma of a text such as s,/,-,g with all of them on the line.
	bool isCommaOfText(std::string_view line, std::size_t comma, bool hasTwoParts) {
		if(line[comma] != ',') return false;
		std::size_t closing = line.find(',', comma + 1);
		if(hasTwoParts && closing != text::npos) closing = line.find(',', closing + 1);
		return closing != text::npos;
	}

	// The delimiter after the word of a text, text::npos when the word stands for something else.
	std::size_t delimiterAfter(std::string_view line, std::size_t at, std::size_t wordEnd, bool hasTwoParts) {
		const std::size_t start = at - std::min(at, LOOKED_BACK);
		const std::string_view before = line.substr(start, at - start);
		if(regex::matches(BEFORE_NAME, before)) return text::npos;
		const std::size_t delimiter = pastSpaces(line, wordEnd);
		if(delimiter >= line.size() || text::isWordByte(line[delimiter])) return text::npos;
		if(delimiter > wordEnd && AFTER_SPACES.find(line[delimiter]) == text::npos) return text::npos;
		if(AFTER_NAME.find(line[delimiter]) == text::npos || regex::matches(BINDING, before)) return delimiter;
		if(!isCommaOfText(line, delimiter, hasTwoParts)) return text::npos;
		return delimiter;
	}
}

perlTexts::opened perlTexts::patternAt(std::size_t at) {
	return {openedBy('/'), at + 1};
}

perlTexts::opened perlTexts::quotedAt(std::string_view line, std::size_t at) {
	if(!text::contains("qmsty", line.substr(at, 1))) return {};
	const std::string_view word = wordAt(line, at);
	const bool hasTwoParts = word == "s" || word == "tr" || word == "y";
	if(!hasTwoParts && !text::isOneOf(word, {"q", "qq", "qw", "qr", "m"})) return {};
	const std::size_t delimiter = delimiterAfter(line, at, at + word.size(), hasTwoParts);
	if(delimiter == text::npos) return {};
	reading text = openedBy(line[delimiter]);
	text.hasSecond = hasTwoParts;
	return {text, delimiter + 1};
}

std::size_t perlTexts::readOn(std::string_view line, std::size_t at, reading& text) {
	const std::size_t length = line.size();
	for(std::size_t place = at; place < length; place++) {
		const char character = line[place];
		if(text.closing == '\0') {
			if(startsComment(line, place)) return length;
			if(character != ' ' && character != '\t') text = openedBy(character);
		} else if(character == '\\') {
			place++;
		} else if(character == text.closing && text.nested > 0) {
			text.nested--;
		} else if(character == text.closing) {
			closePart(text);
			if(!text.isOpen()) return place;
		} else if(character == text.opening && text.nested < MOST_NESTED) {
			text.nested++;
		}
	}
	return length;
}
