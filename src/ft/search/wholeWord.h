#pragma once
#include <string>

// What word=true takes for a word, as grep -w does: a match no word character touches on either side.
class wholeWord {
public:
	// The class of one word character. The letters outside ASCII count, which \w alone leaves out: caf is no word of
	// café. A quote mark or dash outside ASCII does not.
	static const std::string CHARACTER;
	// The PCRE held to whole words.
	static std::string pattern(const std::string& source);
};
