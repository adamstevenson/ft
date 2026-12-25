#include "unpackedBody.h"

#include <algorithm>

namespace {
	constexpr std::size_t ROOM_BYTES = 65536;
	// Each more costs memory and time, and no server uses so many.
	constexpr std::size_t MOST_ENCODINGS = 5;
	const std::string MISNAMED = "the body is not in the encoding its header names: ";

	// What "deflate" stands for: zlib's wrapping, and from some servers the bare content.
	class deflateReader : public byteCodec {
	public:
		progress step(std::string_view& input, room& output, bool isLast) override {
			if(!content) {
				const std::size_t taken = std::min(HEADER_BYTES - start.size(), input.size());
				start += input.substr(0, taken);
				input.remove_prefix(taken);
				if(start.size() < HEADER_BYTES && !isLast) return progress::going;
				content = byteCodecs::deflateDecoder();
				if(isZlib()) content = byteCodecs::zlibDecoder();
				std::string_view first = start;
				return outcomeOf(content->step(first, output, false));
			}
			return outcomeOf(content->step(input, output, isLast));
		}

	private:
		static constexpr std::size_t HEADER_BYTES = 2;

		std::string start;
		byteCodecs::made content;

		// RFC 1950: the method is in the low half of the first byte, and both make a multiple of 31.
		bool isZlib() const {
			constexpr int DEFLATE = 8;
			if(start.size() < HEADER_BYTES || (start[0] & 15) != DEFLATE) return false;
			const int header = static_cast<unsigned char>(start[0]) << 8 | static_cast<unsigned char>(start[1]);
			return header % 31 == 0;
		}

		progress outcomeOf(progress reached) {
			if(reached == progress::failed) return failedFor(content->problem());
			return reached;
		}
	};

	// Nothing for an encoding that is not read.
	byteCodecs::made decoderFor(const std::string& encoding) {
		if(encoding == "gzip" || encoding == "x-gzip") return byteCodecs::gzipDecoder();
		if(encoding == "deflate") return std::make_unique<deflateReader>();
		if(encoding == "br") return byteCodecs::brotliDecoder();
		if(encoding == "zstd") return byteCodecs::zstdDecoder();
		return nullptr;
	}
}

// The last one named was applied last, so it is undone first.
unpackedBody::unpackedBody(const Strings& contentEncodings, std::size_t most) : most(most) {
	Strings names = text::split(",", text::lower(text::join(",", contentEncodings)));
	std::reverse(names.begin(), names.end());
	for(const std::string& name : names) addDecoder(text::trim(name));
}

void unpackedBody::addDecoder(const std::string& encoding) {
	// Some servers send "none", which no standard names, for a body as it is.
	const bool isPlain = encoding.empty() || encoding == "identity" || encoding == "none";
	// What lies below an encoding that is not read stays in it.
	if(isPlain || !reason.empty() || !unread.empty()) return;
	byteCodecs::made codec = decoderFor(encoding);
	if(!codec) {
		unread = encoding;
	} else if(decoders.size() == MOST_ENCODINGS) {
		reason = MISNAMED + "it names more than " + std::to_string(MOST_ENCODINGS);
	} else {
		decoders.push_back({std::move(codec), std::string(ROOM_BYTES, '\0')});
	}
}

bool unpackedBody::take(std::string_view bytes) {
	return reason.empty() && pass(0, bytes, false);
}

void unpackedBody::finish() {
	const std::size_t count = decoders.size();
	for(std::size_t place = 0; place < count && reason.empty(); place++) {
		if(pass(place, "", true) && !decoders[place].isDone) reason = "the compressed body ends before its end";
	}
}

// Hands the bytes to the decoder at this place, and what it makes of them to the next; past the last one they are kept.
bool unpackedBody::pass(std::size_t place, std::string_view bytes, bool isLast) {
	if(place == decoders.size()) return keep(bytes);
	decoder& own = decoders[place];
	bool isMoving = true;
	while(isMoving && !own.isDone) {
		const std::size_t given = bytes.size();
		byteCodec::room output = {own.room.data(), own.room.size()};
		const byteCodec::progress reached = own.codec->step(bytes, output, isLast);
		const std::size_t filled = own.room.size() - output.left;
		own.made += filled;
		// One between two encodings counts too: a few bytes can stand for more than there is time to unpack.
		if(own.made > most || !pass(place + 1, std::string_view(own.room).substr(0, filled), false)) return false;
		if(reached == byteCodec::progress::failed) {
			reason = MISNAMED + own.codec->problem();
			return false;
		}
		own.isDone = reached == byteCodec::progress::done;
		isMoving = filled > 0 || bytes.size() < given;
	}
	return true;
}

bool unpackedBody::keep(std::string_view bytes) {
	if(text.size() + bytes.size() > most) return false;
	text += bytes;
	return true;
}
