#include "conditionText.h"

#include <algorithm>

namespace {
	constexpr std::string_view BLANK_CHARACTERS = " \t\n\v\f\r";
	constexpr std::string_view OPERATOR_STARTS = "!=<>~";
	// A longer one before the one it starts with.
	constexpr std::string_view OPERATORS[] = {"!=", "!~", ">=", "<=", "==", "=~", "=", "~", ">", "<"};
	constexpr std::string_view BEFORE_QUOTE = "=<>~,";
	constexpr std::string_view AFTER_QUOTE = ",&|";

	bool isBlank(char character) {
		return BLANK_CHARACTERS.find(character) != text::npos;
	}

	// The operator at the start of a text, '' for none.
	std::string_view operatorAt(std::string_view text) {
		for(const std::string_view written : OPERATORS) {
			if(text.starts_with(written)) return written;
		}
		return "";
	}

	std::string operatorOf(std::string_view written) {
		if(written == "==") return "=";
		if(written == "=~") return "~";
		return std::string(written);
	}

	// Where the first operator after the first character starts; npos for none.
	std::size_t firstOperator(std::string_view text) {
		std::size_t at = text.find_first_of(OPERATOR_STARTS, 1);
		while(at != text::npos && operatorAt(text.substr(at)).empty()) at = text.find_first_of(OPERATOR_STARTS, at + 1);
		return at;
	}

	char closerOf(char opener) {
		if(opener == '[') return ']';
		if(opener == '{') return '}';
		if(opener == '(') return ')';
		return '\0';
	}
}

conditionText::conditionText(const std::string& given) : text(text::trim(given)) {
	std::transform(CLOSERS.begin(), CLOSERS.end(), lastClosers.begin(),
		[this](char closer) { return text.rfind(closer); });
}

Strings conditionText::pieces(joiner between) const {
	Strings found = allPieces(between);
	std::erase(found, "");
	return found;
}

Strings conditionText::allPieces(joiner between) const {
	Strings found;
	const auto add = [&](std::size_t start, std::size_t end) {
		found.push_back(text::trim(std::string_view(text).substr(start, end - start)));
	};
	const std::size_t size = text.size();
	std::size_t start = 0;
	std::size_t at = 0;
	while(at < size) {
		const std::size_t whole = wholeLength(at);
		const std::size_t joined = joinerLength(at, between);
		if(whole > 0) {
			at += whole;
		} else if(joined > 0) {
			add(start, at);
			at += joined;
			start = at;
		} else {
			at += std::max<std::size_t>(1, blanksAt(at));
		}
	}
	add(start, size);
	return found;
}

Strings conditionText::innerNames() const {
	Strings names;
	const std::size_t size = text.size();
	std::size_t at = 0;
	while(at < size) {
		const std::size_t whole = wholeLength(at);
		const std::size_t blanks = blanksAt(at);
		if(whole > 0 || blanks == 0) {
			at += std::max<std::size_t>(1, whole);
			continue;
		}
		at += blanks;
		std::size_t end = at;
		while(end < size && !isBlank(text[end]) && OPERATOR_STARTS.find(text[end]) == text::npos) end++;
		const std::size_t after = end + blanksAt(end);
		const std::string_view written = operatorAt(std::string_view(text).substr(after));
		if(end == at || written.empty()) continue;
		names.push_back(text.substr(at, end - at));
		at = after + written.size();
	}
	return names;
}

std::optional<conditionText::parts> conditionText::partsOf(std::string_view given) {
	const std::string_view condition = text::trimmed(given, BLANK_CHARACTERS);
	const std::size_t at = firstOperator(condition);
	if(at == text::npos) return std::nullopt;
	const std::string_view written = operatorAt(condition.substr(at));
	const parts read{text::trimRight(condition.substr(0, at), BLANK_CHARACTERS), operatorOf(written),
		text::trimLeft(condition.substr(at + written.size()), BLANK_CHARACTERS)};
	// A line break in either is the break between two conditions that nothing joins.
	if(text::contains(read.name, "\n") || text::contains(read.value, "\n")) return std::nullopt;
	return read;
}

std::string conditionText::unquoted(const std::string& value) {
	const bool isQuoted = value.size() > 1 && (value.front() == '"' || value.front() == '\'')
		&& value.back() == value.front();
	if(!isQuoted) return value;
	return value.substr(1, value.size() - 2);
}

bool conditionText::isClosedAfter(char closer, std::size_t at) const {
	const std::size_t last = lastClosers[CLOSERS.find(closer)];
	return last != text::npos && last > at;
}

std::size_t conditionText::wholeLength(std::size_t at) const {
	if(text[at] == '"' || text[at] == '\'') return quotedLength(at);
	const char closer = closerOf(text[at]);
	if(closer == '\0' || !isClosedAfter(closer, at)) return 0;
	return text.find(closer, at + 1) - at + 1;
}

std::size_t conditionText::quotedLength(std::size_t at) const {
	const bool opens = at == 0 || isBlank(text[at - 1]) || BEFORE_QUOTE.find(text[at - 1]) != text::npos;
	if(!opens || !isClosedAfter(text[at], at)) return 0;
	const std::size_t after = text.find(text[at], at + 1) + 1;
	const bool closes = after == text.size() || isBlank(text[after]) || AFTER_QUOTE.find(text[after]) != text::npos;
	if(!closes) return 0;
	return after - at;
}

std::size_t conditionText::joinerLength(std::size_t at, joiner between) const {
	if(between == joiner::BLANKS) return blanksAt(at);
	if(between == joiner::AND_SIGN) return signLength(at, "&&");
	if(between == joiner::EITHER) return std::max(signLength(at, "||"), wordLength(at, "or"));
	std::size_t comma = signLength(at, ",");
	if(between == joiner::COMMA) return comma;
	if(between == joiner::COMMA_OR_AND) return std::max(comma, wordLength(at, "and"));
	if(comma == 1) comma = 0;
	return std::max({comma, wordLength(at, "and"), signLength(at, "&&")});
}

std::size_t conditionText::signLength(std::size_t at, std::string_view sign) const {
	const std::size_t start = at + blanksAt(at);
	if(!std::string_view(text).substr(start).starts_with(sign)) return 0;
	const std::size_t end = start + sign.size();
	return end + blanksAt(end) - at;
}

std::size_t conditionText::wordLength(std::size_t at, std::string_view word) const {
	const std::size_t start = at + blanksAt(at);
	const std::size_t end = start + word.size();
	if(start == at || blanksAt(end) == 0 || text::lower(text.substr(start, word.size())) != word) return 0;
	return end + blanksAt(end) - at;
}

std::size_t conditionText::blanksAt(std::size_t at) const {
	if(at >= text.size()) return 0;
	return std::min(text.find_first_not_of(BLANK_CHARACTERS, at), text.size()) - at;
}
