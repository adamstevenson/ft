#pragma once
#include "byteStream.h"

#include <memory>
#include <string>
#include <string_view>

// A file whose bytes are not its text: compressed in one of the formats of compression, UTF-16/32 with a byte order
// mark, or a single-byte charset (legacyCharset). The text readers (show, grep, tail, stats, tally, table, json) read
// it as the text it holds and say how it was read.
class decodedFile {
public:
	// How much of a file tells whether it is binary.
	static constexpr std::size_t SNIFF_BYTES = 8192;

	// Whether a file that starts with these bytes is binary: a NUL is among the first SNIFF_BYTES. UTF-16 and UTF-32
	// text has them too, so ask readsAsText() as well.
	static bool looksBinary(std::string_view head);

	// "gzip-compressed", the wide encoding ("UTF-16LE", "UTF-32BE" ...) or the single-byte charset ("ISO-8859-1",
	// "CP1252") of a file read through a decoder; '' for a file read as its bytes.
	static std::string encodingOf(const std::string& path);
	// The file's first bytes, enough to tell how it is read; '' for what is not a readable file. The calls
	// that take them let a walk over many files open each one once.
	static std::string headOf(const std::string& path);
	// The same for a path known to be a regular file, which saves the call that asks.
	static std::string headOfRegular(const std::string& path);
	// Whether a head is all the file holds.
	static bool isWhole(std::string_view head);
	static std::string encodingOf(const std::string& path, std::string_view head);
	// "gzip", "xz" ... for a compressed file, else ''.
	static std::string compressionOf(const std::string& path);
	static std::string compressionIn(const std::string& path, std::string_view head);
	// Whether encodingOf() told a compression.
	static bool isCompression(std::string_view encoding);
	// "does not decompress: ..." with the decoder's reason for such a compressed file, "holds over 256MB of text" for one
	// too long to be read, '' for a sound one. The file is decompressed to its end to tell.
	static std::string damageOf(const std::string& path);
	// Whether the file is one this class reads as text: a wide encoding, or a compressed file whose content is not binary
	// (a .tar.gz decompresses to a tar, which is).
	static bool readsAsText(const std::string& path);
	// Whether a reader gets text from the file at all, as its bytes or through a decoder.
	static bool holdsText(const std::string& path);
	static bool holdsText(const std::string& path, std::string_view head);
	// The file's text: a compressed file decompressed, a wide encoding or a single-byte charset decoded to UTF-8, anything
	// else its bytes.
	static std::string text(const std::string& path);
	// The same as a stream; a plain file is streamed, not loaded.
	static std::unique_ptr<byteStream> open(const std::string& path);
	// The words a reader adds where it names the file: "gzip-compressed, read decompressed", "UTF-16LE decoded to
	// UTF-8" or "not UTF-8, decoded from ISO-8859-1"; '' for a plain file.
	static std::string howRead(const std::string& path);
};
