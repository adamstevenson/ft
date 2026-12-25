#include "base64.h"
#include "compression.h"
#include "encodedText.h"
#include "textCodec.h"

namespace {
	std::string packedAs(const std::string& bytes, const std::string& format) {
		return compression::packed(byteStream::ofText(bytes), format)->rest();
	}

	// Compressed bytes come as text in base64 more often than not, so that is undone on the way.
	std::optional<std::string> unpackedFrom(const std::string& bytes, const std::string& format) {
		std::optional<std::string> content = compression::unpackedText(bytes, format, MOST_UNPACKED_BYTES);
		if(content) return content;
		const std::optional<std::string> decoded = base64::decoded(bytes);
		if(!decoded || decoded->empty()) return std::nullopt;
		return compression::unpackedText(*decoded, format, MOST_UNPACKED_BYTES);
	}

	// zlib marks its start with two bytes that a text may have too; the others are told by compression.
	bool isIn(const std::string& bytes, const std::string& format) {
		if(encodedText::isText(bytes)) return false;
		if(format != "zlib") return compression::formatIn(bytes) == format;
		constexpr int DEFLATE = 8;
		if(bytes.size() < 2 || (bytes[0] & 15) != DEFLATE) return false;
		const int header = static_cast<unsigned char>(bytes[0]) << 8 | static_cast<unsigned char>(bytes[1]);
		return header % 31 == 0 && compression::unpackedText(bytes, format, MOST_UNPACKED_BYTES).has_value();
	}
}

textCodecs codecsOf::compressed() {
	textCodecs codecs;
	for(const std::string& format : compression::formats()) {
		textCodec codec = {format, [format](const std::string& bytes) { return isIn(bytes, format); },
			[format](const std::string& bytes) { return unpackedFrom(bytes, format); }, nullptr, true};
		if(compression::isWritten(format)) {
			codec.encoded = [format](const std::string& bytes) { return packedAs(bytes, format); };
		}
		codecs.push_back(codec);
	}
	return codecs;
}
