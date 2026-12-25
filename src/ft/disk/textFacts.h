#pragma once
#include <string>
#include <string_view>

class byteStream;

// What a file's bytes are: text or binary, the encoding, the line endings, whether it ends with a
// newline and how many lines it has, read once through.
class textFacts {
public:
	static textFacts read(const std::string& path, long long size);

	// "text, ASCII, LF line endings, ends with a newline, 12 lines", "text, UTF-16 little-endian",
	// "binary: PNG image data", "empty".
	const std::string& text() const { return words; }
	long long lines() const { return lineCount; }
	bool isText() const { return holdsText; }
	bool isReadable() const { return couldRead; }

private:
	std::string words;
	long long lineCount = 0;
	bool holdsText = false;
	bool couldRead = true;

	// start is what has been read off the stream already, one byte or more.
	void readText(byteStream& stream, std::string_view start, long long size);
};
