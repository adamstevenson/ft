#pragma once
#include "textEdit.h"

#include <string>

// A deletion whose text began with the blank line above a block and ended with the one below it leaves the blocks on
// either side with none between them.
class joinedBlocks {
public:
	// "it took out the blank lines on both sides ...", '' when the deletion from this content left a blank line, or the
	// start or end of the file.
	static std::string words(const std::string& content, const textEdit& edit);
};
