#pragma once
#include "textEdit.h"

#include <string>

// An anchor that ends mid-line, replaced by text that ends with what already follows the anchor, writes that text
// twice: an anchor that stopped before a line's ';', with a replacement ending in ';', leaves ';;'.
class doubledJoin {
public:
	// "the replacement ends with ';' and ...", '' when the edit of this content doubled nothing.
	static std::string words(const std::string& content, const textEdit& edit);
};
