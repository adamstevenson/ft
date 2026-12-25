#pragma once
#include "text.h"

#include <string>
#include <string_view>
#include <vector>

// Lines without their endings. They are views: the text they were cut from must outlive them.
using lineViews = std::vector<std::string_view>;

// Lines counted from 0, both ends included.
struct lineSpan {
	std::size_t first;
	std::size_t last;
};

// The same, with what the caller should be told about how it was found.
struct lineBlock {
	std::size_t first;
	std::size_t last;
	std::string note;
};

namespace lineShape {
	inline bool isBlank(std::string_view line) {
		return line.find_first_not_of(text::whitespace) == text::npos;
	}

	inline std::size_t indentOf(std::string_view line) {
		return text::leadingRun(line, " \t");
	}

	inline bool startsWithWord(std::string_view line, std::string_view word) {
		line.remove_prefix(indentOf(line));
		return line.starts_with(word) && (line.size() == word.size() || !text::isWordByte(line[word.size()]));
	}

	// The first character past the indentation, '\0' for a blank line.
	inline char firstOf(std::string_view line) {
		if(isBlank(line)) return '\0';
		return line[line.find_first_not_of(text::whitespace)];
	}
}
