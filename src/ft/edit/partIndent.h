#pragma once
#include "textEdit.h"

#include <string>

// An anchor that starts partway through its line's indentation still matches, and the blanks before it stay. A
// replacement with other indentation than the anchor's then lands deeper or shallower than what was typed, and the
// lines it adds below, counted from the anchor's indentation, land shallower than its first.
class partIndent {
public:
	// "the anchor began inside the indentation of '$count = 1000;' ...", '' when the edit of this content keeps the line's
	// indentation or replaces all of it.
	static std::string words(const std::string& content, const textEdit& edit);
	// Why the edit is not to be made: anchor and replacement start with the same part of the line's indentation, and the
	// lines the replacement adds below were counted from that part. '' for an edit to make.
	static std::string refusal(const std::string& content, const textEdit& edit);
};
