#include "base64.h"
#include "compression.h"
#include "encodedText.h"
#include "fail.h"
#include "files.h"
#include "textCodec.h"

namespace {
	std::string packedAs(const std::string& bytes, const std::string& format) {
		return compression::packed(byteStream::ofText(bytes), format)->rest();
	}

	// What became of compressed bytes.
	struct unpacking {
		std::string content;
		bool isTooLarge = false;
		// Why they are damaged, '' when they are not.
		std::string problem;
	};

	unpacking unpackingOf(const std::string& bytes, const std::string& format) {
		const std::unique_ptr<byteStream> stream = compression::unpacked(byteStream::ofText(bytes), format, "");
		unpacking result;
		result.content = stream->read(MOST_UNPACKED_BYTES + 1);
		result.isTooLarge = result.content.size() > MOST_UNPACKED_BYTES;
		if(result.isTooLarge || stream->isSound()) return result;
		result.problem = files::lastProblem();
		if(result.problem.empty()) result.problem = "the content is damaged";
		return result;
	}

	// Compressed bytes come as text in base64 more often than not, so that is undone on the way.
	std::optional<std::string> unpackedFrom(const std::string& bytes, const std::string& format) {
		unpacking result = unpackingOf(bytes, format);
		if(!result.problem.empty()) {
			const std::optional<std::string> decoded = base64::decoded(bytes);
			if(decoded && !decoded->empty()) result = unpackingOf(*decoded, format);
		}
		if(result.isTooLarge) fail("the " + format + " content is over 256MB unpacked, more than decode reads");
		if(!result.problem.empty()) fail("this is not valid " + format + ": " + result.problem);
		return std::move(result.content);
	}

	// zlib marks its start with two bytes that a text may have too, so its content has to be sound, however large it is;
	// the others are told by compression.
	bool isIn(const std::string& bytes, const std::string& format) {
		if(encodedText::isText(bytes)) return false;
		if(format != "zlib") return compression::formatIn(bytes) == format;
		constexpr int DEFLATE = 8;
		if(bytes.size() < 2 || (bytes[0] & 15) != DEFLATE) return false;
		const int header = static_cast<unsigned char>(bytes[0]) << 8 | static_cast<unsigned char>(bytes[1]);
		return header % 31 == 0 && unpackingOf(bytes, format).problem.empty();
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
