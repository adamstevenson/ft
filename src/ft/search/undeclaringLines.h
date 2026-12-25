#pragma once
#include "codeReader.h"
#include "fencedPassages.h"
#include "fileFormat.h"

#include <optional>
#include <string_view>

// The lines of a file that declare nothing, whatever they look like: those that start inside a comment or a text, as in
// commented-out code, a docstring or a here-document, and the fenced passages of a markdown text. Asked line by line, in
// order.
class undeclaringLines {
public:
	// The format must outlive it.
	explicit undeclaringLines(const fileFormat& format);

	bool holds(std::string_view line);
	// Whether the text ends inside a comment or a text, as one does whose quotes were misread.
	bool isLeftOpen() const { return reader && reader->isAwayFromCode(); }

private:
	bool hasFences;
	fencedPassages fences;
	std::optional<codeReader> reader;
};
