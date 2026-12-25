#pragma once
#include "json.h"

#include <optional>
#include <string>

// An INI file as PHP reads one: section => its settings, a setting outside any section beside them. A value is its
// text, less the quotes around it, or a boolean for an unquoted on/yes/true or off/no/false/none in any case.
// name[] = and name[key] = make a list or a map, whose values under a section are always text. A ${NAME} that quotes
// or a backslash keep from being filled in has a backslash in front.
struct iniText {
	Json settings;
	// Whether a value is not among them, as a later line gives its key another.
	bool losesValue = false;

	// Nothing for a file that does not parse.
	static std::optional<iniText> read(const std::string& text);
};
