#pragma once
#include <string>
#include <string_view>

// The numbers given to stats directly, which are to stand one to a line and come as 10,20,30 or 10 20 30 as well.
class numberList {
public:
	// A text of one line that is nothing but several numbers, with each on a line of its own; any other text as it is,
	// since of several lines each may be a row of columns. 1,234 is one number.
	static std::string onLines(const std::string& given);
	static bool holdsSeveral(std::string_view line);
};
