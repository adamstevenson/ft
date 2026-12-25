#include "doubledEscape.h"

#include <cctype>

namespace {
	// Two backslashes before a letter, a digit, a blank or a quote mean one in the text as often as one too many.
	bool isEscapedMark(char character) {
		return std::ispunct(static_cast<unsigned char>(character)) != 0 && character != '\\' && character != '\''
			&& character != '"';
	}
}

std::optional<habitBreak> doubledEscape::in(const std::string& written, const std::string& file) {
	std::size_t start = written.find('\\');
	while(start != std::string::npos) {
		const std::size_t end = written.find_first_not_of('\\', start);
		if(end == std::string::npos) return std::nullopt;
		if(end - start == 2 && isEscapedMark(written[end])) {
			const std::string escape = written.substr(end - 1, 2);
			if(const std::optional<habitBreak> found = fileHabit(escape, 1).brokenBy("\\" + escape, file, written)) return found;
		}
		start = written.find('\\', end);
	}
	return std::nullopt;
}
