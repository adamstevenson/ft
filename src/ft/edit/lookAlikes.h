#pragma once
#include <string>
#include <string_view>

// Characters taken for another one or not seen at all: the spaces of Unicode, zero-width signs, curly quotes, dashes.
// An anchor typed with the plain one misses a line that looks the same on every screen. Measured: Haiku 4.5 sent five
// refused calls for one no-break space, shown two lines alike and no reason.
class lookAlikes {
public:
	struct character {
		char32_t code;
		std::size_t length;
	};

	// How far two texts go on alike.
	struct likeRun {
		std::size_t anchorEnd = 0;
		std::size_t fileEnd = 0;
	};

	// The character at an offset; a byte outside UTF-8 counts as one.
	static character at(std::string_view text, std::size_t offset);
	// What it is read as: a space for U+00A0, " for a curly quote, 0 for a zero-width sign, any other as itself.
	static char32_t readAs(char32_t code);
	// The text with a plain space for each space of Unicode and without zero-width signs.
	static std::string withPlainSpaces(std::string_view text);
	// From the start of both, a character and its look-alike counting as the same.
	static likeRun alike(std::string_view anchor, std::string_view file);

	// "; the file has U+00A0 NO-BREAK SPACE there where the anchor has a plain space: ..." with the way to write it in
	// JSON, for two lines that part at an offset over such a character; '' when they part over any other.
	static std::string words(std::string_view anchorLine, std::string_view fileLine, std::size_t offset);
};
