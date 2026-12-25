#pragma once
#include "json.h"
#include "text.h"

// A model copies an example's quoting into a value (size:"\"+128k\"", limit:"'5'"), and the quotes then
// arrive as part of it. A number, and a value its spec marks bare (a size, an age, a type letter), never
// holds a quote, so one wrapping pair or one stray quote at either end is dropped and a note says how the
// value was read. ftmcp reads a call's arguments through it, and the CLI its flags.
class copiedQuotes {
public:
	struct reading {
		Json values;
		// "size was read as +128k, without the quotes around it", one per value changed.
		Strings notes;
	};

	// Both by param name.
	static reading unquoted(const Json& params, const Json& values);
};
