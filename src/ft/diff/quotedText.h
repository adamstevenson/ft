#pragma once
#include "text.h"

#include <string_view>

// A text that starts with a quote, ' or ", as .env and INI files hold one.
class quotedText {
public:
	// Where its quote closes, npos when it stays open. A backslash escapes inside double quotes only.
	static std::size_t closingQuote(std::string_view written) {
		const char quote = written[0];
		for(std::size_t at = 1; at < written.size(); at++) {
			if(quote == '"' && written[at] == '\\') {
				at++;
				continue;
			}
			if(written[at] == quote) return at;
		}
		return text::npos;
	}
};
