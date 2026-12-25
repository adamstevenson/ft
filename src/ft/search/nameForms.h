#pragma once
#include "text.h"

#include <string>

// The word a search asked for, in the forms a line search misses: a match that runs over several lines, a line that
// ends with the word where the pattern wants more after it, a line that gives the word another name or gives something
// else the word for a name, and several declarations of it. It reads text only, whatever the file type.
// Measured: runs grepping `implements.*RateProvider` missed a header wrapped over three lines and an import under
// another name, and took a second interface of the same name for the first; `implements\s+\w+` missed the same header,
// as what follows its implements starts with a backslash. `export { RETRY_LIMIT as MAX_RETRIES }` was read past for the
// line that declares a MAX_RETRIES of its own.
class nameForms {
public:
	// "RateProvider: 1 match runs over several lines ...; 2 lines declare RateProvider ..." for each word the patterns
	// ask for, one a pattern or one each side of its |, that turns up in any of the forms, and a note of its own on the
	// other names it is given; the first few words are followed. bares are the patterns as given, patterns the same
	// delimited.
	static Strings notes(const Strings& bares, const Strings& patterns, const Strings& paths);
	// The same without the matches over several lines, for a search that finds those itself.
	static Strings namings(const Strings& bares, const Strings& patterns, const Strings& paths);
};
