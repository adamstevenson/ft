#pragma once
#include "text.h"

#include <string>
#include <string_view>

// The formats bytes are written in as text or packed in, each called by its name, and how a text shows which it is in.
class encodedText {
public:
	static Strings formats();
	// Those that can be written too.
	static Strings encodings();

	// The format the text is most likely in, '' when none fits.
	static std::string detect(const std::string& text);
	static std::string decode(const std::string& text, const std::string& format);
	static std::string encode(const std::string& bytes, const std::string& format);

	// Valid UTF-8 with no control characters other than tab and line breaks.
	static bool isText(std::string_view bytes);
};
