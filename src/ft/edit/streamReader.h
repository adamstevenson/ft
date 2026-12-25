#pragma once
#include "byteStream.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>

class streamWriter;

// A file's lines in order, each with its line ending apart.
class streamReader {
public:
	struct line {
		std::string_view content;
		// "\n", "\r\n", or "" for a last line that has none.
		std::string_view terminator;
	};

	// The file's bytes, as an edit reads them.
	static streamReader ofFile(const std::string& path);

	// Nothing at the end. The views hold until the next call.
	std::optional<line> nextLine();
	// The lines read so far.
	long long lineCount() const { return lineNumber; }
	bool hadTrailingTerminator() const { return endedWithTerminator; }
	// Hands the unread rest of the file to the writer as it is.
	void drainInto(streamWriter& writer);

private:
	streamReader(std::unique_ptr<byteStream> stream, const std::string& path);
	void requireSound() const;

	std::unique_ptr<byteStream> stream;
	std::string path;
	long long lineNumber = 0;
	bool endedWithTerminator = true;
};
