#pragma once
#include "wording.h"

#include <string>

// What an answer says of the lines or cells PCRE gave up on (regex::lastFailed). Read as "no match", they would make a
// count wrong without a word.
class patternLimit {
public:
	// "2 lines could not be checked: the pattern takes too many steps on them, or they are not UTF-8".
	static std::string words(long long count, const std::string& one, const std::string& many) {
		std::string them = "them, or they are";
		if(count == 1) them = "it, or it is";
		return quantity::of(count, one, many) + " could not be checked: the pattern takes too many steps on " + them
			+ " not UTF-8";
	}
	// The same as a clause that ends a sentence; '' for none.
	static std::string clause(long long count, const std::string& one, const std::string& many) {
		if(count == 0) return "";
		return "; " + words(count, one, many);
	}
};
