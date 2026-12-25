#pragma once
#include <string>
#include <string_view>

// A line that starts with a byte order mark, as the first of a UTF-8 file may. The mark is no part of its text: ^ stands
// behind it, as in a UTF-16 file, whose mark the decoder takes off.
namespace markedLine {
	// The line as the delimited pattern is to be matched with it: without the mark, unless only the mark makes it match.
	std::string_view readFor(const std::string& pattern, std::string_view line);
}
