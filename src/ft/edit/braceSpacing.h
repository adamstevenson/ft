#pragma once
#include "fileHabit.h"

#include <optional>
#include <string>

// A file that puts its opening brace one way after a parenthesis, "){" or ") {", and never the other, has a style of
// its own; an edit that brings in the other way breaks it unseen.
class braceSpacing {
public:
	// Nothing when the text written into the file fits it.
	static std::optional<habitBreak> in(const std::string& written, const std::string& file);
};
