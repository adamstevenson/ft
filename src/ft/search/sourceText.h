#pragma once
#include <string>

// A file read for its declarations, compressed or in another encoding as the other readers take it.
struct sourceText {
	// The file itself: a link given is followed.
	std::string path;
	std::string content;

	// Refuses what is no text file.
	static sourceText of(const std::string& given);
	// ", UTF-16LE decoded to UTF-8" for a verdict; '' for a file read as its bytes.
	std::string readingWords() const;
};
