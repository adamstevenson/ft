#include "smallText.h"

#include "compression.h"
#include "decodedFile.h"
#include "encodingFacts.h"
#include "files.h"
#include "legacyCharset.h"

namespace {
	constexpr std::size_t MOST_BYTES = 1048576;

	std::optional<std::string> decompressed(std::string_view bytes, const std::string& format, const std::string& path) {
		std::optional<std::string> text = compression::unpackedText(bytes, format, MOST_BYTES, path);
		if(text && decodedFile::looksBinary(*text)) return std::nullopt;
		return text;
	}
}

std::optional<std::string> smallText::of(const std::string& path) {
	const std::optional<struct stat> status = files::status(path);
	if(!status || !S_ISREG(status->st_mode) || status->st_size > static_cast<long long>(MOST_BYTES)) return std::nullopt;
	std::optional<std::string> bytes = files::read(path);
	if(!bytes) return std::nullopt;
	const std::string format = decodedFile::compressionIn(path, *bytes);
	if(!format.empty()) return decompressed(*bytes, format, path);
	std::string text = encodingFacts::readableText(std::move(*bytes));
	if(decodedFile::looksBinary(text)) return std::nullopt;
	const std::string charset = legacyCharset::of(text);
	if(charset.empty()) return text;
	return legacyCharset::toUtf8(text, charset);
}
