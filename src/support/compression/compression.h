#pragma once
#include "byteStream.h"
#include "text.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>

// The compression formats, each by its name: gzip, xz, lzma, lzip, bzip2, zstd, lz4, brotli, and zlib and deflate, the
// two other wrappings of what gzip holds.
namespace compression {
	// What the name of a compressed file ends in, as a part of a pattern.
	inline constexpr const char* SUFFIX_PATTERN = "(?:\\.(?:gz|xz|bz2|zst|lz4|br|lzma|lz))";

	// The format of a file by its first bytes, and by its name as well where they leave it open, as those of brotli do;
	// '' for none.
	std::string formatOf(const std::string& name, std::string_view head);
	// By the first bytes alone.
	std::string formatIn(std::string_view head);
	// By the end of the name alone, "xz" for "a.log.xz"; '' for none.
	std::string formatNamed(std::string_view name);
	// ".xz" for "xz"; '' for zlib and deflate, which make no files.
	std::string suffixFor(const std::string& format);
	// The names of all of them.
	Strings formats();
	// lzip is only read.
	bool isWritten(const std::string& format);

	// The content of a compressed stream, and the other way round. Damaged content ends the stream as not sound, with the
	// reason in files::lastProblem(). So does something else after content of zstd, lz4 or brotli; after that of another
	// format it is left to unreadTails, with this path of the file the content comes from, '' for none.
	std::unique_ptr<byteStream> unpacked(std::unique_ptr<byteStream> packed, const std::string& format,
		const std::string& path);
	std::unique_ptr<byteStream> packed(std::unique_ptr<byteStream> plain, const std::string& format);
	// The content of a compressed file; nothing when it cannot be opened, with the reason in files::lastProblem().
	std::unique_ptr<byteStream> openedFile(const std::string& path, const std::string& format);
	// The whole content of a text, nothing when it is damaged or longer than this. The path is as for unpacked().
	std::optional<std::string> unpackedText(std::string_view packed, const std::string& format, std::size_t most,
		const std::string& path = "");
}
