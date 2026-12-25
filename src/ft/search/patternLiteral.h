#pragma once
#include "text.h"

#include <string>

// What a pattern requires as plain text.
class patternLiteral {
public:
	static bool isPlain(const std::string& pattern);
	// What stands on each side of the | outside any group; the pattern itself for one with none.
	static Strings alternatives(const std::string& pattern);
	// The longest run of characters the pattern matches only as themselves on every line it matches: outside
	// groups and classes, an escaped metacharacter as itself, an atom a quantifier follows left out. took
	// (\d+)ms gives "took ". '' when an alternation outside any group lets a line match without any run.
	// It reads what callers write, not all of PCRE, so it is for hints; a search skips text by required().
	static std::string longest(const std::string& pattern);
	// Text that is on every line this delimited pattern ('~took \d+ms~i') matches, so a line without it need not
	// be tried; '' when that cannot be told for certain.
	static std::string required(const std::string& delimited);
};
