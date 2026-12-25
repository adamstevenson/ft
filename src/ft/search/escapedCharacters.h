#pragma once
#include "text.h"

#include <string>

class lineFilter;
class searchTargets;

// A literal search whose text names a character by an escape, \u200b, \x{200b}, \xA0 or \t. Measured: fixed=true with
// \u200b found the one line that held those six signs, and the file with the character itself was never named.
class escapedCharacters {
public:
	// The text with each such escape as the character it names.
	static std::string decoded(const std::string& written);
	// "fixed reads \u200b as written; the character it names is on 1 line: captions/harbor.txt:3", '' for a text with no
	// such escape, and for a \t that names nothing in the files, since a path may hold one.
	static std::string words(const std::string& written, const std::string& modifiers, const searchTargets& targets,
		const lineFilter& filter);
};
