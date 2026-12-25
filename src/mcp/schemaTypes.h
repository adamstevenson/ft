#pragma once
#include "json.h"

#include <string>

// The values of a call as the types its tool's schema gives them. A model often writes one value where the schema asks
// for a list, a whole list as JSON text, and a number or a true as text. properties are the schema's.
namespace schemaTypes {
	// One text (or number) for a list of them, as where="a=1" for where=["a=1"], is meant as a one-item list. A whole
	// JSON list sent as one text is that list, read as it was meant rather than refused for a turn. A list of objects,
	// or a parameter that also takes a text, is left to its tool, which decodes the JSON itself.
	void readLists(Json& arguments, const Json& properties);
	// Reads "false" as false and "5" as 5, and takes an empty text for a value not given. Answers what is wrong with
	// the first value that is no such thing, 'force is true or false, not "no"', or '' when there is none: guessed at,
	// "no" would switch force on, "5m" would be 5, and 1.9 for a whole number 1.
	std::string readScalars(Json& arguments, const Json& properties);
	// 'action is new or list or clean, not "create"' for the first text that is none of those its parameter takes, or ''.
	std::string unknownChoice(const Json& arguments, const Json& properties);
}
