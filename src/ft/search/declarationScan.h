#pragma once
#include "byteStream.h"
#include "fileFormat.h"
#include "orderedMap.h"

#include <string>

// The lines of a file its format outlines: classes, functions, methods, consts, headings, sections. A header whose
// parameter list runs over several lines is joined into one. Those in a comment or a text (undeclaringLines) are left
// out.
class declarationScan {
public:
	// The most lines one header is joined from: parentheses still open past it never close in a header.
	static constexpr long long HEADER_LINES = 12;
	// The most of a declaration worth listing: a minified file is one line.
	static constexpr std::size_t SHOWN_WIDTH = 400;

	static declarationScan of(byteStream& stream, const fileFormat& format);

	// Line number => declaration text.
	const orderedMap<long long, std::string>& declarations() const { return found; }
	long long lineCount() const { return lines; }

private:
	orderedMap<long long, std::string> found;
	long long lines = 0;
};
