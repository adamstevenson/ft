#pragma once
#include <memory>
#include <string>
#include <string_view>

// One direction of a compression format, fed and emptied piece by piece.
class byteCodec {
public:
	// Done is the end of the content; the input left then follows it.
	enum class progress { going, done, failed };

	// Where a step writes: what it has filled is taken off the front.
	struct room {
		char* at;
		std::size_t left;

		void take(std::size_t bytes) {
			at += bytes;
			left -= bytes;
		}
	};

	virtual ~byteCodec() = default;
	// Takes what it can off the input and fills the room. isLast says that no input follows this one; a step then given
	// no input that fills nothing and is still going has met content that was cut off.
	virtual progress step(std::string_view& input, room& output, bool isLast) = 0;
	// Why it failed.
	const std::string& problem() const { return reason; }

protected:
	progress failedFor(const std::string& why) {
		reason = why;
		return progress::failed;
	}

private:
	std::string reason;
};

// Reads files made of several members one after the other, as cat of two compressed files gives. Zeros after a member
// are padding, and are passed over.
class memberDecoder : public byteCodec {
public:
	progress step(std::string_view& input, room& output, bool isLast) final;

protected:
	explicit memberDecoder(char firstByte) : firstByte(firstByte) {}
	// Whether a member may start with this byte.
	virtual bool startsMember(char first) const { return first == firstByte; }
	// The same within a member; done at its end.
	virtual progress decode(std::string_view& input, room& output) = 0;
	virtual void startMember() = 0;

private:
	char firstByte;
	bool isBetweenMembers = false;
};

// Each is made for the library that knows the format; a decoder reads every form of it its name covers.
namespace byteCodecs {
	using made = std::unique_ptr<byteCodec>;

	// The three wrappings of deflate.
	made gzipDecoder();
	made gzipEncoder();
	made zlibDecoder();
	made zlibEncoder();
	made deflateDecoder();
	made deflateEncoder();
	// .xz, .lzma and .lz, told apart by their first bytes.
	made lzmaDecoder();
	made xzEncoder();
	made lzmaEncoder();
	made bzip2Decoder();
	made bzip2Encoder();
	made zstdDecoder();
	made zstdEncoder();
	made brotliDecoder();
	made brotliEncoder();
	made lz4Decoder();
	made lz4Encoder();
}
