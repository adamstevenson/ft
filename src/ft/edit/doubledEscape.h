#pragma once
#include "fileHabit.h"

#include <optional>
#include <string>

// An edit that writes \\~ in a file that has only \~. An edit arrives as JSON, at times inside JSON, and each layer
// doubles a backslash, so one too many is easily typed. Measured: Haiku 4.5 wrote '\\~' three times where the task and
// the file had '\~'.
class doubledEscape {
public:
	// Nothing when the text written into the file has none.
	static std::optional<habitBreak> in(const std::string& written, const std::string& file);
};
