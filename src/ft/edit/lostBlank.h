#pragma once
#include "textEdit.h"

#include <string>

// A replacement without the blank line that parted the replaced text from the line above or below it, so that the two
// now touch. Measured: Haiku 5.5 ended the anchor with a blank line and the replacement without, and a method stood
// right under a constant.
class lostBlank {
public:
	// "it took out the blank line between 'const A = 1;' and 'function b() {' ...", '' when the edit of this content
	// took none, or wrote as many blank lines as it took.
	static std::string words(const std::string& content, const textEdit& edit);
};
