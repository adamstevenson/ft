#pragma once
#include "textEdit.h"

#include <string>

// An anchor that starts after its line's indentation, replaced by lines put before the anchor's own text, moves that
// text to a line of the replacement, which carries only the indentation typed there. Less than the line had is a slip:
// the rest of the block stays where it was.
class lostIndent {
public:
	// "the line '$margin' had 3 characters of indentation and now has 2 ...", '' when the edit of this content lost none.
	static std::string words(const std::string& content, const textEdit& edit);
};
