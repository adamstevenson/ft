#pragma once
#include "text.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A text file's charset, byte order mark, line endings, final newline, indentation and hidden characters.
class encodingFacts {
public:
	static constexpr long long SIZE_LIMIT = 67108864;
	// Measured: told only how to convert a Latin-1 file, a model rewrote one it was asked to count in and leave alone.
	static constexpr const char* READ_AS_IT_IS = "ft reads such a file as it is, so reading, searching or counting needs "
		"no conversion";

	// "NO-BREAK SPACE" for U+00A0: the name of a character that is not seen, or taken for a plain space.
	static std::string characterName(char32_t code);
	// "UTF-16LE", "UTF-32BE" and so on when the file starts with the byte order mark of a wide encoding,
	// else ''. Only the first four bytes are read.
	static std::string wideMarkOf(const std::string& path);
	// The same for a file's first bytes, already read.
	static std::string wideMarkIn(std::string_view head);
	// A file's bytes as text: UTF-16 and UTF-32 as UTF-8, any other content as it is.
	static std::string readableText(std::string bytes);
	// The facts of text already read, such as a file ft show has in hand.
	static encodingFacts ofBytes(std::string bytes);
	static encodingFacts ofFile(const std::string& path);

	bool isBinary() const { return charsetName == "binary"; }
	// Latin-1 and Windows-1252 are read off bytes that are not UTF-8, which any single-byte charset
	// could have written.
	bool isGuess() const { return charsetName == "Latin-1" || charsetName == "Windows-1252"; }
	bool isWide() const { return text::startsWith(bom, "UTF-16") || text::startsWith(bom, "UTF-32"); }
	const std::string& charset() const { return charsetName; }
	const std::string& bytes() const { return content; }

	// charset; BOM; line endings; final newline; indentation; hidden characters.
	std::string described() const;
	// The same facts as raw values: charset, line endings, BOM, final newline, indentation, hidden count.
	std::string record() const;
	// What makes the file worth a look, a few words each.
	Strings problems() const;
	// The hidden characters as a note says them, or '' when there are none.
	std::string hiddenSummary() const;

	struct conversion {
		std::string bytes;
		// "UTF-16LE to UTF-8", '' when nothing had to change.
		std::string change;
		// What the charset has no character for and '?' stands for in bytes, "0xE9 at 1:4 is no character of UTF-8"; ''
		// when nothing was lost.
		std::string loss;
	};

	// The content as UTF-8 without a BOM. A guessed charset is read as from.
	conversion toUtf8(const std::string& from) const;

private:
	// Lines indented with tabs, and with spaces.
	struct indentCounts {
		long long tab = 0;
		long long space = 0;
	};

	struct hiddenCharacter {
		char32_t code = 0;
		long long count = 0;
		// line:column of the first ones.
		Strings places;
	};

	std::string content;
	std::string bom;
	// Where the text starts, after any BOM.
	std::size_t bodyAt = 0;
	std::string charsetName;
	// The body as UTF-8, for a UTF-16 or UTF-32 file only.
	std::string decoded;
	// Where the body of such a file first holds what is no character, nothing when it is sound.
	std::optional<std::size_t> brokenAt;

	std::string_view body() const { return std::string_view(content).substr(bodyAt); }
	// The body as UTF-8 for a UTF-16 or UTF-32 file, else the body itself.
	std::string_view readable() const;
	std::string detectCharset() const;
	// UTF-8 but for some bytes.
	bool isDamaged() const;
	// The place in the body of the first byte that is no part of a character of UTF-8.
	std::size_t firstStray() const;
	// conversion::loss for the place in the body where decoding it from the charset first lost something.
	std::string lossAt(const std::optional<std::size_t>& place, const std::string& charset) const;
	std::string charsetText() const;
	std::string bomText() const;
	std::string endingText() const;
	// yes, no or empty.
	std::string finalNewline() const;
	indentCounts indentation() const;
	// tabs, spaces, mixed or none.
	std::string indentKind() const;
	std::string indentText() const;
	std::vector<hiddenCharacter> hiddenCharacters() const;
	std::string hiddenText() const;
};
