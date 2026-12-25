#pragma once
#include "text.h"

#include <string>
#include <string_view>

// Asks one text for several words, or for one in any case.
namespace answerWords {
	inline bool hasAll(std::string_view answer, const Strings& words) {
		for(const std::string& word : words) {
			if(!text::contains(answer, word)) return false;
		}
		return true;
	}

	inline bool hasNone(std::string_view answer, const Strings& words) {
		for(const std::string& word : words) {
			if(text::contains(answer, word)) return false;
		}
		return true;
	}

	inline bool hasInAnyCase(std::string_view answer, std::string_view word) {
		return text::contains(text::lower(answer), text::lower(word));
	}
}
