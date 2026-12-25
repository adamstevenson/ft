#pragma once
#include "lineHint.h"

#include <string>

class nearMatch {
public:
	// Why an anchor is not in the content, the likeliest cause first; '' when nothing in it comes close.
	static std::string explain(const std::string& content, const std::string& search);
	// The same with the text at the line the caller named looked at first.
	static std::string explainAt(const std::string& content, const std::string& search, const lineHint& hint);
	// The first line that is not empty, '' when there is none.
	static std::string firstLine(const std::string& text);
};
