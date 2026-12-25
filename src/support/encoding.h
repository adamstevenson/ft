#pragma once
#include <optional>
#include <string>
#include <string_view>

// UTF-8 text by its characters, and conversion between charsets.
namespace encoding {
	// What some programs put before UTF-8 text.
	constexpr std::string_view BYTE_ORDER_MARK = "\xEF\xBB\xBF";
	std::string_view withoutMark(std::string_view text);

	bool isUtf8(std::string_view text);
	bool isAscii(std::string_view text);
	// The bytes of the valid UTF-8 character starting at this offset, 0 when there is none.
	std::size_t characterLength(std::string_view text, std::size_t at);
	// The text without the characters that its two ends cut in two.
	std::string_view wholeCharacters(std::string_view text);
	// The bytes one U+FFFD stands for where the text is not UTF-8.
	std::size_t brokenLength(std::string_view text, std::size_t at);
	char32_t codePointAt(std::string_view text, std::size_t at);
	std::string characterFor(char32_t codePoint);

	// Characters, a byte outside UTF-8 counting as one.
	std::size_t length(std::string_view text);
	// The last count characters.
	std::string lastCharacters(std::string_view text, std::size_t count);
	// The text with U+FFFD for each run of bytes that is not UTF-8.
	std::string scrubbed(std::string_view text);

	// The text in another charset ("ISO-8859-1", "CP1252", "UTF-16LE" ...); a character the target has no
	// byte for becomes '?', and so does a byte that is none of from's characters. The offset of the first such place goes
	// to firstLoss, for a caller that must lose nothing. Nothing when either charset is not known here.
	std::optional<std::string> converted(std::string_view text, const std::string& to, const std::string& from,
		std::optional<std::size_t>* firstLoss = nullptr);
	bool knowsCharset(const std::string& name);
	// The bytes of its smallest unit: 2 for UTF-16, 4 for UTF-32, 1 for most others.
	std::size_t unitBytes(const std::string& charset);
}
