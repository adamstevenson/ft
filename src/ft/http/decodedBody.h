#pragma once
#include <string>

// A body as UTF-8, without a byte order mark. One in another charset is read by that mark, by the charset its
// Content-Type names or by the one its HTML names.
struct decodedBody {
	std::string text;
	// The charset it was decoded from, '' for UTF-8 and for a body left as it came.
	std::string charset;

	static decodedBody of(const std::string& body, const std::string& contentType);
};
