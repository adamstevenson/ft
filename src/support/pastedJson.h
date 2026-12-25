#pragma once
#include "json.h"

#include <string>

// A map or a list that a model handed over as JSON text. Anchors and replacements carry a file's own tabs and newlines, and
// with those bytes raw inside its literals strict JSON refuses the whole text, so it is read again with them escaped.
// A text that gives a key twice in one object is not read, as the first of the two values, such as a file's list of
// edits, would be lost without a word.
namespace pastedJson {
	// Null for a text that holds neither.
	Json decoded(const std::string& json);
	// The value itself, or what its text holds when that is a map or a list.
	Json orDecoded(const Json& value);
	// The files of a string that goes on after its own file's list with the next one: [...], "b.php": [...]; null for
	// any other value. Models write this form, and send a whole batch again when it is refused.
	Json filesRunTogether(const std::string& file, const Json& given);
}
