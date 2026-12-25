#pragma once
#include "orderedMap.h"

#include <optional>
#include <string>

// A .env file's settings, read as a shell sources it: export ignored, a comment after an unquoted value dropped.
struct envSettings {
	// KEY => its value in double quotes, whatever quotes the file gives it, so that values of one meaning are one text.
	// A $ or a backtick that stands for itself has a backslash there, unlike one that is expanded. \n, \r and \t stay
	// as they are between double quotes, where a shell and other readers of these files disagree on them.
	orderedMap<std::string, std::string> values;
	// Whether a key is set twice, of which only the last value is kept.
	bool repeatsKey = false;

	// Nothing when a line is no assignment or leaves a quote open.
	static std::optional<envSettings> of(const std::string& text);
};
