#pragma once
#include <string>
#include <string_view>
#include <vector>

using Strings = std::vector<std::string>;

// Byte-string helpers. Offsets and lengths count bytes; encoding.h counts characters.
namespace text {
	constexpr std::size_t npos = std::string::npos;
	constexpr std::string_view whitespace{" \n\r\t\v\0", 6};

	std::string trim(std::string_view text, std::string_view characters = whitespace);
	std::string trimLeft(std::string_view text, std::string_view characters = whitespace);
	std::string trimRight(std::string_view text, std::string_view characters = whitespace);
	// What trim leaves, as a view into the text, for a loop over many lines or cells.
	std::string_view trimmed(std::string_view text, std::string_view characters = whitespace);

	// The pieces between delimiters, always at least one. A positive limit caps the count, the last
	// piece keeping the rest; a negative one drops that many pieces from the end.
	Strings split(std::string_view delimiter, std::string_view text, long long limit = 0);
	std::string join(std::string_view separator, const Strings& parts);
	std::string replace(std::string_view search, std::string_view with, std::string_view subject,
		long long* count = nullptr);
	std::string repeat(std::string_view text, long long times);

	long long countOf(std::string_view text, std::string_view needle);
	bool contains(std::string_view text, std::string_view needle);
	bool startsWith(std::string_view text, std::string_view prefix);
	bool endsWith(std::string_view text, std::string_view suffix);
	bool isOneOf(std::string_view text, const Strings& choices);

	// The part from start, length bytes of it. Negative values count from the end; out of range is ''.
	std::string part(std::string_view text, long long start);
	std::string part(std::string_view text, long long start, long long length);

	// ASCII only, as the bytes of other characters must not change.
	std::string lower(std::string_view text);
	std::string upper(std::string_view text);

	std::string padLeft(std::string_view text, std::size_t width, char with = ' ');
	std::string padRight(std::string_view text, std::size_t width, char with = ' ');
	// Breaks at spaces so no line passes width; a longer word is cut.
	std::string wrap(std::string_view text, std::size_t width);
	std::string format(const char* pattern, ...) __attribute__((format(printf, 1, 2)));

	// How many leading bytes are all in characters.
	std::size_t leadingRun(std::string_view text, std::string_view characters);

	// A letter, a digit or _, in ASCII.
	inline bool isWordByte(char byte) {
		const char lowered = static_cast<char>(byte | 0x20);
		return (byte >= '0' && byte <= '9') || byte == '_' || (lowered >= 'a' && lowered <= 'z');
	}
	bool isDigits(std::string_view text);
	bool isHexDigits(std::string_view text);
	// A whole decimal number, with sign, fraction, exponent and outer spaces allowed.
	bool isNumeric(std::string_view text);
	// The number the text starts with, 0 for none.
	long long toInteger(std::string_view text);
	double toReal(std::string_view text);

	// Numbers by their size and before every other text, those byte by byte: negative, 0 or positive.
	int compareValues(std::string_view left, std::string_view right);
	// "a.log.9" before "a.log.10".
	int compareNaturally(std::string_view left, std::string_view right);
	// 0 to 100: how much of the two texts their common runs cover.
	double similarPercent(std::string_view left, std::string_view right);

	// One argument of a POSIX shell command line.
	std::string shellQuoted(std::string_view argument);
	// A command line of these arguments.
	std::string shellLine(const Strings& arguments);
	// The same, but as it is when a shell reads it as one plain word: for a command shown to a person.
	std::string shellWord(std::string_view argument);
}
