#pragma once
#include <string>
#include <string_view>

// The UTF-8 byte order mark before a file's first line. It is not seen where the file is shown, so an edit takes it for
// no part of that line and keeps it, unless the caller names the mark: that is how it is taken out.
class leadingMark {
public:
	// The bytes of the mark that a text starts with, 0 for none.
	static std::size_t lengthIn(std::string_view text);
	static bool isNamedIn(std::string_view anchor);
	// The same for a pattern, which may write it \x{FEFF} or \xEF\xBB\xBF.
	static bool isNamedInPattern(std::string_view pattern);
};
