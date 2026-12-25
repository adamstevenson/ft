#pragma once
#include <string>
#include <string_view>

// Text in a single-byte charset. A file with no NUL byte that is not valid UTF-8 was written in one: most likely
// ISO-8859-1, or CP1252 when it holds bytes 0x80-0x9F, which ISO-8859-1 leaves to control codes. One with as many
// characters of UTF-8 outside ASCII as bytes that are no part of one is UTF-8 all the same, damaged in places, as a
// single-byte charset gives such a character only by a rare chance. Readers decode the text to UTF-8, so a UTF-8
// pattern such as é finds the byte 0xE9; an edit decodes it the same way and encodes its result back, so the file
// keeps its charset.
class legacyCharset {
public:
	// "ISO-8859-1", "CP1252", or '' for bytes that are UTF-8 (ASCII is), damaged or not, or binary.
	static std::string of(std::string_view bytes);
	// of() for a file, read once per run and judged by its first 4MB.
	static std::string ofFile(const std::string& path);
	static bool isOne(const std::string& encoding);
	// Whether a text is written with other bytes in one: UTF-8 with characters outside ASCII. Text in no UTF-8 was given
	// as the bytes meant.
	static bool changes(std::string_view text);
	static std::string howRead(const std::string& charset);
	// The charset an edit keeps: of(), when the bytes come back unchanged through UTF-8, which the five bytes CP1252
	// leaves undefined do not; '' means the edit works on the bytes as they are.
	static std::string keptBy(std::string_view bytes);
	static std::string toUtf8(std::string_view bytes, const std::string& charset);
	// UTF-8 text as the charset's bytes for the file at path, refused, naming the characters, when the charset has
	// no byte for some of them.
	static std::string fromUtf8(std::string_view text, const std::string& charset, const std::string& path);
	// "kept ISO-8859-1: ..." for an edit or rewrite that encoded its UTF-8 text to the file's charset.
	static std::string keptNote(const std::string& charset);
};
