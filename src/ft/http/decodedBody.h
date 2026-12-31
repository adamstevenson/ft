#pragma once
#include <cstddef>
#include <string>

// A body as UTF-8, without a byte order mark. One in another charset is read by that mark, by the charset its
// Content-Type names or by the one its XML declaration or its HTML names.
struct decodedBody {
	std::string text;
	// The charset it was decoded from, '' for UTF-8 and for a body left as it came.
	std::string charset;
	// The bytes that are no part of a character in a body that says it is UTF-8. The text has U+FFFD in their place.
	std::size_t strays = 0;

	// One that was cut may end within a character.
	static decodedBody of(const std::string& body, const std::string& contentType, bool isCut = false);
};
