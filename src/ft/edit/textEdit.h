#pragma once
#include <string>

// Bytes of a text and what goes in their place.
struct textEdit {
	std::size_t offset;
	std::size_t length;
	std::string replacement;
	// Whether it takes a block out, not only some text for an empty one.
	bool isDeletion = false;

	std::size_t end() const { return offset + length; }
};
