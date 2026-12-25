#pragma once
#include "regex.h"
#include "text.h"

#include <optional>
#include <string>
#include <string_view>

// A caller's pattern, written without delimiters, made ready for regex::.
class regexTools {
public:
	// The pattern with its delimiters; one that does not compile is refused. A dot, [^x] or \D takes a whole character of
	// UTF-8, and a byte that is no part of one as one of its own. A pattern that names bytes, as \xE2 does, is matched
	// with bytes, and one with a code point above \xFF, as \x{200B}, only with characters.
	static std::string delimit(const std::string& barePattern, const std::string& modifiers = "");
	// '' when the pattern compiles, with characters if it needs that, else what PCRE says is wrong with it.
	static std::string problem(const std::string& barePattern, const std::string& modifiers = "");
	// Every match of a delimited pattern as its value: the first capture group when the pattern has one, else the
	// whole match. grep -o, tally and stats all read a match this way.
	static Strings matchedValues(const std::string& pattern, std::string_view text);
	// The first of those values as a view into the text, for a count over every line of a large file; false when the
	// pattern does not match.
	static bool firstValue(const std::string& pattern, std::string_view text, std::string_view& value);
	// A reference to a group the pattern never captures expands to nothing: "costs $100" with a groupless pattern
	// would become "costs 0". Refused instead.
	static void requireReferencedGroups(const std::string& barePattern, const std::string& modifiers,
		const std::string& replacement);
	// Nothing for a pattern that does not compile.
	static std::optional<int> captureGroupCount(const std::string& barePattern, const std::string& modifiers);
};
