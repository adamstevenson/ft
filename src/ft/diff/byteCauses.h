#pragma once
#include "text.h"

#include <string>

// Why two texts differ in bytes where a reader sees the same text: a BOM, line endings, the final newline
// (whole-file causes), trailing whitespace and indentation (line causes).
class byteCauses {
public:
	byteCauses(const std::string& leftLabel, const std::string& left, const std::string& rightLabel,
		const std::string& right);

	bool sameText() const { return isSameText; }
	// A text without line breaks counts as one with LF.
	bool endingsDiffer() const { return hasOtherEndings; }
	// Of texts that are the same: whether a line with text has another indentation.
	bool indentationDiffers() const { return hasOtherIndentation; }
	Strings all() const;

private:
	bool isSameText;
	bool hasOtherEndings;
	bool hasOtherIndentation = false;
	Strings fileCauses;
	Strings lineCauses;
};
