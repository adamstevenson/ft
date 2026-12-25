#include "patternLiteral.h"

#include "regex.h"

#include <algorithm>
#include <cctype>

namespace {
	// The characters that make a pattern more than its text.
	const std::string METACHARACTERS = "~[\\\\.^$|?*+()\\[\\]{}]~";
	// The characters that are no literal of their own outside a group.
	constexpr std::string_view OPERATORS = ".^$|?*+{";

	// The patterns longest() reads the way PCRE does: no inline options, verbs, \Q, or escapes that take more than
	// one character, no POSIX class, no quantifier on part of a character, no count but {3}, {3,} and {3,5}.
	const std::string PLAINLY_WRITTEN = "~^(?:"
		"[^\\\\({\\[\\x80-\\xFF]|[\\x80-\\xFF](?![?*+{])|\\{(?:(?!\\s*[\\d,])|\\d+(?:,\\d*)?\\})"
		"|\\\\(?:[dDsSwWbBhHntrfeAzZ]|[^A-Za-z0-9])"
		"|\\((?!\\*|\\?(?![:=!>|]|<[=!]))"
		"|\\[\\^?\\]?(?:[^\\]\\\\\\[]|\\\\(?:[dDsSwWbhHntrfe]|[^A-Za-z0-9])|\\[(?![:.=]))*\\]"
		")*$~sD";

	struct atom {
		// '' when it is no literal: a class, a group, an operator, an escape such as \d.
		std::string_view text;
		std::size_t width;
	};

	// The bytes of the character class opening here, to its closing bracket.
	std::size_t classWidth(std::string_view pattern, std::size_t at) {
		const std::size_t length = pattern.size();
		std::size_t end = at + 1;
		if(end < length && pattern[end] == '^') end++;
		if(end < length && pattern[end] == ']') end++;
		while(end < length && pattern[end] != ']') {
			if(pattern[end] == '\\') end++;
			end++;
		}
		return std::min(length, end + 1) - at;
	}

	// The bytes of the count opening here, {3} or {2,5}; 0 for a brace that opens none, or any other character.
	std::size_t countWidth(std::string_view pattern, std::size_t at) {
		if(at >= pattern.size() || pattern[at] != '{') return 0;
		const std::size_t close = pattern.find_first_not_of("0123456789,", at + 1);
		if(close == text::npos || close == at + 1 || pattern[close] != '}') return 0;
		return close + 1 - at;
	}

	atom atomAt(std::string_view pattern, std::size_t at) {
		const char character = pattern[at];
		if(character == '\\') {
			const std::string_view next = pattern.substr(at + 1, 1);
			if(next.empty() || std::isalnum(static_cast<unsigned char>(next[0]))) return {{}, 2};
			return {next, 2};
		}
		if(character == '[') return {{}, classWidth(pattern, at)};
		if(const std::size_t width = countWidth(pattern, at)) return {{}, width};
		if(character == '(' || character == ')' || OPERATORS.find(character) != text::npos) return {{}, 1};
		return {pattern.substr(at, 1), 1};
	}

	// Whether a quantifier starts here, making the atom before it optional or repeated.
	bool isQuantified(std::string_view pattern, std::size_t at) {
		if(at >= pattern.size()) return false;
		const char next = pattern[at];
		return next == '?' || next == '*' || next == '+' || countWidth(pattern, at) > 0;
	}
}

bool patternLiteral::isPlain(const std::string& pattern) {
	return !regex::matches(METACHARACTERS, pattern);
}

Strings patternLiteral::alternatives(const std::string& pattern) {
	Strings found;
	long long depth = 0;
	std::size_t start = 0;
	std::size_t at = 0;
	while(at < pattern.size()) {
		const char character = pattern[at];
		if(character == '|' && depth == 0) {
			found.push_back(pattern.substr(start, at - start));
			start = at + 1;
		}
		if(character == '(') depth++;
		if(character == ')') depth = std::max(0LL, depth - 1);
		at += atomAt(pattern, at).width;
	}
	found.push_back(pattern.substr(std::min(start, pattern.size())));
	return found;
}

std::string patternLiteral::longest(const std::string& pattern) {
	std::string longest;
	std::string run;
	long long depth = 0;
	std::size_t at = 0;
	while(at < pattern.size()) {
		const char character = pattern[at];
		if(character == '|' && depth == 0) return "";
		const atom atom = atomAt(pattern, at);
		if(character == '(') depth++;
		if(character == ')') depth = std::max(0LL, depth - 1);
		at += atom.width;
		if(depth == 0 && !atom.text.empty() && !isQuantified(pattern, at)) {
			run += atom.text;
			continue;
		}
		if(run.size() > longest.size()) longest = run;
		run.clear();
	}
	if(run.size() > longest.size()) return run;
	return longest;
}

std::string patternLiteral::required(const std::string& delimited) {
	const std::size_t close = delimited.rfind(delimited[0]);
	if(text::contains(delimited.substr(close), "i")) return "";
	const std::string pattern = delimited.substr(1, close - 1);
	if(!regex::matches(PLAINLY_WRITTEN, pattern)) return "";
	return longest(pattern);
}
