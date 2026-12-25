#pragma once
#include "textEdit.h"

#include <string>

// A slash that had one more backslash before it in the replaced text. JSON reads \/ as a slash alone, so an escape
// typed that way arrives without its backslash and looks right to the one who sent it.
class lostSlashEscape {
public:
	// "'\/g' is written '/g': ...", '' when the edit of this content took no backslash from a slash.
	static std::string words(const std::string& content, const textEdit& edit);
};
