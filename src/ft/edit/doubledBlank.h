#pragma once
#include "textEdit.h"

#include <optional>
#include <string>

// A replacement that ends with a blank line, put where one already followed the anchor, leaves two in a row, and so
// does one that starts with a blank line below another, or one of blank lines only beside another. It counts only in a
// file that had two in a row nowhere or hardly anywhere: where they are the file's own style, as between Python's
// functions, they are no slip.
class doubledBlank {
public:
	// Of edits to this content of a file that was this before any; both must outlive it.
	doubledBlank(const std::string& content, const std::string& original) : content(content), original(original) {}

	// "it leaves two blank lines in a row after '};' ...", '' when the edit doubled none.
	std::string words(const textEdit& edit);

private:
	const std::string& content;
	const std::string& original;
	// How rare two in a row are in the file. It takes a pass over it, so it is worked out once an edit asks.
	std::optional<std::string> rareness;
};
