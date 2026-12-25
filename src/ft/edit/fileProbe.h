#pragma once
#include "text.h"

#include <string>
#include <vector>

// A file checked without being loaded: it exists, can be read, and is text by its first 8KB.
class fileProbe {
public:
	static fileProbe probe(const std::string& path);
	// A file read through decodedFile (gzip, UTF-16/32), whose bytes are binary by the NUL check but whose text is
	// not. Only a reader uses it: nothing is ever written through it.
	static fileProbe ofDecodedText(const std::string& path);
	// Checks every path before anything is written.
	static std::vector<fileProbe> probeAll(const Strings& paths);

	// The file itself: a symlink given is followed.
	const std::string& path() const { return ownPath; }
	long long size() const { return byteCount; }
	// The line ending of its first line, "\n" or "\r\n".
	const std::string& terminator() const { return lineEnding; }

private:
	fileProbe(const std::string& path, const std::string& terminator);

	std::string ownPath;
	long long byteCount;
	std::string lineEnding;
};
