#pragma once
#include "argParser.h"

#include <string>

// Per-file placeholders ({file} {basename} {stem} {ext} {dir}) in replacement text, so one call can write something
// different into each file. Only under --expand: braces are ordinary characters in most languages, and rewriting
// them unasked would corrupt content.
class nameExpander {
public:
	static std::string apply(const std::string& text, const std::string& path, const flagValues& flags);
};
