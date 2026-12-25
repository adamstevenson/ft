#include "markedLine.h"

#include "encoding.h"
#include "regex.h"

std::string_view markedLine::readFor(const std::string& pattern, std::string_view line) {
	const std::string_view text = encoding::withoutMark(line);
	if(text.size() == line.size() || regex::matches(pattern, text) || !regex::matches(pattern, line)) return text;
	return line;
}
