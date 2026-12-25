#pragma once
#include "textEdit.h"

#include <string>

// A line the edit keeps, its indentation typed again with one space more or fewer. Code is indented anew by whole
// levels, so a single space on a single line is a slip.
class strayBlank {
public:
	// "'if (ready) {' had 9 characters of indentation and is written with 8 ...", '' when the edit of this content keeps
	// every such line's indentation, changes it by more, or changes several lines so.
	static std::string words(const std::string& content, const textEdit& edit);
};
