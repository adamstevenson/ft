#pragma once
#include "text.h"

#include <string>

// How several files' names all end, each digit written as 9 (9999-99-99.csv), when that end holds a date or a long
// number.
class numberedEnding {
public:
	// From its first letter or digit on; '' for fewer than two files, or an end with too few digits.
	static std::string of(const Strings& paths);
	static bool isOn(const std::string& path, const std::string& ending);
	// The one file with such a number elsewhere in its name, when all the others, three or more, share an ending; ''
	// for none.
	static std::string oddOneOf(const Strings& paths);
};
