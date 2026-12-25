#pragma once
#include "text.h"

#include <string>

// Paths given to a command that show nothing to work on.
namespace absentPaths {
	// "no such file or folder: a.txt, b.txt; cannot look at keys/c.txt: Permission denied": each reason once with its
	// paths, as a file in a folder this user may not enter may well be there. nothing says what a free path lacks.
	std::string words(const Strings& paths, const std::string& nothing = "no such file or folder");
}
