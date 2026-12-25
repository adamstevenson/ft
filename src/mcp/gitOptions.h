#pragma once
#include "text.h"

// How git reads the options of its commands.
namespace gitOptions {
	// The words less each one that is the value of the option before it, as in --sort committerdate. Such a word is no
	// name and no option, whatever it looks like.
	inline Strings withoutValues(const Strings& words, const Strings& valuedOptions) {
		Strings kept;
		bool isValue = false;
		for(const std::string& word : words) {
			if(!isValue) kept.push_back(word);
			isValue = !isValue && text::isOneOf(word, valuedOptions);
		}
		return kept;
	}
}
