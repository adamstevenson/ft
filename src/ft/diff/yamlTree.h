#pragma once
#include "json.h"

#include <optional>
#include <string>

// A YAML file as a JSON one: mappings as objects, sequences as lists, a boolean word as a boolean, and every other
// scalar as its text with its quotes taken off, so 8080 and "8080" are one value. The boolean words are YAML 1.1's:
// true/false, yes/no and on/off, each in lower, Capitalized or UPPER case. Quotes change no such value, so "False" is
// false too, but only without quotes are ~ and null (Null, NULL) the null that an empty value is. Text after | or >
// is always text. It reads the block YAML config files are written in, with flow lists and maps and literal or folded
// text among it. Anchors, aliases, tags, merge keys, several documents, a key given twice or a tab in an indent leave
// a file unread, and ft diff then compares its text.
class yamlTree {
public:
	// Nothing for a file this reader does not take.
	static std::optional<Json> read(const std::string& text);
};
