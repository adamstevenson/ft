#include "compression.h"

#include "byteCodec.h"
#include "encoding.h"
#include "files.h"
#include "skippableFrame.h"
#include "text.h"
#include "unreadTails.h"

#include <algorithm>
#include <array>
#include <bit>

namespace {
	using codecMaker = byteCodecs::made (*)();

	struct format {
		const char* name;
		const char* suffix;
		codecMaker decoder;
		codecMaker encoder;
		// Whether its own program refuses a file in which something else follows the content. The others read the content,
		// and the tail is noted.
		bool refusesTail = false;
	};

	constexpr std::array<format, 10> FORMATS = {{
		{"gzip", ".gz", byteCodecs::gzipDecoder, byteCodecs::gzipEncoder},
		{"xz", ".xz", byteCodecs::lzmaDecoder, byteCodecs::xzEncoder},
		{"bzip2", ".bz2", byteCodecs::bzip2Decoder, byteCodecs::bzip2Encoder},
		{"zstd", ".zst", byteCodecs::zstdDecoder, byteCodecs::zstdEncoder, true},
		{"lz4", ".lz4", byteCodecs::lz4Decoder, byteCodecs::lz4Encoder, true},
		{"brotli", ".br", byteCodecs::brotliDecoder, byteCodecs::brotliEncoder, true},
		{"lzma", ".lzma", byteCodecs::lzmaDecoder, byteCodecs::lzmaEncoder},
		{"lzip", ".lz", byteCodecs::lzmaDecoder, nullptr},
		{"zlib", "", byteCodecs::zlibDecoder, byteCodecs::zlibEncoder},
		{"deflate", "", byteCodecs::deflateDecoder, byteCodecs::deflateEncoder},
	}};

	constexpr std::string_view GZIP_MAGIC = "\x1f\x8b";
	constexpr std::string_view XZ_MAGIC = std::string_view("\xfd" "7zXZ\0", 6);
	constexpr std::string_view ZSTD_MAGIC = "\x28\xb5\x2f\xfd";
	constexpr std::string_view LZ4_MAGIC = "\x04\x22\x4d\x18";
	constexpr std::string_view LZIP_MAGIC = "LZIP\x01";
	// Then its block size, a digit from 1, and what a block starts with, or the end of an empty file.
	constexpr std::string_view BZIP2_MAGIC = "BZh";
	constexpr std::string_view BZIP2_BLOCK = "\x31\x41\x59\x26\x53\x59";
	constexpr std::string_view BZIP2_END = "\x17\x72\x45\x38\x50\x90";

	const format& formatCalled(const std::string& name) {
		for(const format& known : FORMATS) {
			if(name == known.name) return known;
		}
		return FORMATS[0];
	}

	bool isBzip2(std::string_view head) {
		const std::size_t blockAt = BZIP2_MAGIC.size() + 1;
		if(!head.starts_with(BZIP2_MAGIC) || head.size() < blockAt) return false;
		const char blockSize = head[blockAt - 1];
		const std::string_view after = head.substr(blockAt, BZIP2_BLOCK.size());
		return blockSize >= '1' && blockSize <= '9' && (BZIP2_BLOCK.starts_with(after) || BZIP2_END.starts_with(after));
	}

	// What a file that begins with skippable frames is told by: the first frame of another kind, '' where these bytes end
	// before it.
	std::string_view afterSkippable(std::string_view head) {
		while(head.size() >= skippableFrame::HEADER_BYTES && skippableFrame::isAt(head)) {
			const std::size_t length = skippableFrame::HEADER_BYTES + skippableFrame::contentBytes(head);
			head.remove_prefix(std::min(length, head.size()));
		}
		return head;
	}

	// Where that frame is not at hand, the file is taken for one of zstd, whose programs write skippable ones.
	std::string formatAfterSkippable(std::string_view head) {
		const std::string_view after = afterSkippable(head);
		if(ZSTD_MAGIC.starts_with(after.substr(0, ZSTD_MAGIC.size()))) return "zstd";
		if(after.starts_with(LZ4_MAGIC)) return "lz4";
		return "";
	}

	// Whether these bytes end before the frame that would tell zstd from lz4.
	bool mayBeLz4(std::string_view head) {
		return skippableFrame::isAt(head) && LZ4_MAGIC.starts_with(afterSkippable(head));
	}

	// A .lzma file has no mark. It starts with its settings in one byte, then the size of its dictionary, a power of two
	// or one and a half, and that of its content, all ones when it was not known.
	bool hasLzmaSizes(std::string_view head) {
		constexpr std::size_t HEADER_BYTES = 13;
		constexpr std::size_t DICTIONARY_AT = 1;
		constexpr std::size_t SIZE_AT = 5;
		constexpr std::uint64_t UNLIKELY_SIZE = 1ULL << 38;
		if(head.size() < HEADER_BYTES) return false;
		const auto numberAt = [head](std::size_t start, std::size_t end) {
			std::uint64_t number = 0;
			for(std::size_t at = end; at > start; at--) number = number << 8 | static_cast<unsigned char>(head[at - 1]);
			return number;
		};
		const std::uint64_t dictionary = numberAt(DICTIONARY_AT, SIZE_AT);
		const std::uint64_t size = numberAt(SIZE_AT, HEADER_BYTES);
		const bool isPlainSize = std::has_single_bit(dictionary)
			|| (dictionary % 3 == 0 && std::has_single_bit(dictionary / 3));
		return dictionary > 0 && isPlainSize && (size == UINT64_MAX || size < UNLIKELY_SIZE);
	}

	// With the settings that programs write unless they are told others: 3 bits of the byte before, none of the position
	// for literals and 2 for the rest. Bytes that no name says more about have to have these.
	bool isUsualLzma(std::string_view head) {
		return hasLzmaSizes(head) && head[0] == '\x5d';
	}

	// With any settings a program can write.
	bool isAnyLzma(std::string_view head) {
		constexpr unsigned SETTINGS = 9 * 5 * 5;
		constexpr unsigned MOST_LITERAL_BITS = 4;
		if(!hasLzmaSizes(head)) return false;
		const unsigned settings = static_cast<unsigned char>(head[0]);
		return settings < SETTINGS && settings % 9 + settings / 9 % 5 <= MOST_LITERAL_BITS;
	}

	// What brotli makes of nothing is one byte, which may be a letter as well.
	bool isBrotliOfNothing(std::string_view head) {
		if(head.size() != 1) return false;
		char room = '\0';
		byteCodec::room output = {&room, 1};
		return byteCodecs::brotliDecoder()->step(head, output, true) == byteCodec::progress::done && output.left == 1;
	}

	// Brotli marks nothing, so a file named .br has to be no text and to decode as far as its first bytes go. They may
	// hold gigabytes, so the first megabyte of what they give has to do.
	bool isBrotli(std::string_view head) {
		constexpr int MOST_ROOMS = 16;
		if(isBrotliOfNothing(head)) return true;
		if(head.empty() || (encoding::isUtf8(head) && !text::contains(head, std::string_view("\0", 1)))) return false;
		const byteCodecs::made decoder = byteCodecs::brotliDecoder();
		std::string room(65536, '\0');
		byteCodec::progress reached = byteCodec::progress::going;
		std::size_t filled = room.size();
		for(int rooms = 0; rooms < MOST_ROOMS && reached == byteCodec::progress::going && filled > 0; rooms++) {
			byteCodec::room output = {room.data(), room.size()};
			reached = decoder->step(head, output, false);
			filled = room.size() - output.left;
		}
		return reached != byteCodec::progress::failed;
	}

	// A stream that is what a codec makes of another one.
	class codecStream : public byteStream {
	public:
		codecStream(std::unique_ptr<byteStream> source, byteCodecs::made codec)
			: source(std::move(source)), codec(std::move(codec)) {}

	protected:
		long long fill(char* into, std::size_t size) override {
			byteCodec::room output = {into, size};
			while(reached == byteCodec::progress::going) {
				const bool hadInput = takeInput();
				if(!source->isSound()) return -1;
				reached = codec->step(input, output, isSourceDone);
				if(output.left < size && reached != byteCodec::progress::failed) return static_cast<long long>(size - output.left);
				if(!hadInput && output.left == size && reached == byteCodec::progress::going) {
					files::setProblem("unexpected end of file");
					return -1;
				}
			}
			if(reached == byteCodec::progress::done) return end();
			if(output.left < size) return static_cast<long long>(size - output.left);
			files::setProblem(codec->problem());
			return -1;
		}

		// What fill() answers when something follows the content.
		virtual long long meetTail() { return 0; }

	private:
		std::unique_ptr<byteStream> source;
		byteCodecs::made codec;
		std::string_view input;
		bool isSourceDone = false;
		byteCodec::progress reached = byteCodec::progress::going;

		long long end() {
			if(takeInput()) return meetTail();
			if(!source->isSound()) return -1;
			return 0;
		}

		// Whether there is any.
		bool takeInput() {
			if(input.empty() && !isSourceDone) {
				input = source->chunk();
				isSourceDone = input.empty();
			}
			return !input.empty();
		}
	};

	// The content of a compressed stream, with a look at what follows it.
	class unpackedStream : public codecStream {
	public:
		// path '' for a stream that is no file.
		unpackedStream(std::unique_ptr<byteStream> packed, const format& packing, const std::string& path)
			: codecStream(std::move(packed), packing.decoder()), packing(packing), path(path) {}

	protected:
		long long meetTail() override {
			if(!packing.refusesTail) {
				unreadTails::add({path, packing.name});
				return 0;
			}
			const std::string name = packing.name;
			files::setProblem("what follows the " + name + " content is not " + name);
			return -1;
		}

	private:
		const format& packing;
		std::string path;
	};
}

std::string compression::formatIn(std::string_view head) {
	if(head.starts_with(GZIP_MAGIC)) return "gzip";
	if(head.starts_with(XZ_MAGIC)) return "xz";
	if(isBzip2(head)) return "bzip2";
	if(head.starts_with(ZSTD_MAGIC)) return "zstd";
	if(head.starts_with(LZ4_MAGIC)) return "lz4";
	if(skippableFrame::isAt(head)) return formatAfterSkippable(head);
	if(head.starts_with(LZIP_MAGIC)) return "lzip";
	if(isUsualLzma(head)) return "lzma";
	return "";
}

std::string compression::formatOf(const std::string& name, std::string_view head) {
	const std::string named = formatNamed(name);
	if(named == "lz4" && mayBeLz4(head)) return named;
	const std::string marked = formatIn(head);
	if(!marked.empty()) return marked;
	if(named == "brotli" && isBrotli(head)) return named;
	if(named == "lzma" && isAnyLzma(head)) return named;
	return "";
}

std::string compression::formatNamed(std::string_view name) {
	const std::string lower = text::lower(name);
	for(const format& known : FORMATS) {
		if(*known.suffix != '\0' && text::endsWith(lower, known.suffix)) return known.name;
	}
	return "";
}

std::string compression::suffixFor(const std::string& format) {
	return formatCalled(format).suffix;
}

Strings compression::formats() {
	Strings names;
	for(const format& known : FORMATS) names.push_back(known.name);
	return names;
}

bool compression::isWritten(const std::string& format) {
	return formatCalled(format).encoder != nullptr;
}

std::unique_ptr<byteStream> compression::unpacked(std::unique_ptr<byteStream> packed, const std::string& format,
	const std::string& path) {
	return std::make_unique<unpackedStream>(std::move(packed), formatCalled(format), path);
}

std::unique_ptr<byteStream> compression::packed(std::unique_ptr<byteStream> plain, const std::string& format) {
	return std::make_unique<codecStream>(std::move(plain), formatCalled(format).encoder());
}

std::unique_ptr<byteStream> compression::openedFile(const std::string& path, const std::string& format) {
	std::unique_ptr<byteStream> file = byteStream::ofFile(path);
	if(!file) return nullptr;
	return unpacked(std::move(file), format, path);
}

std::optional<std::string> compression::unpackedText(std::string_view packed, const std::string& format,
	std::size_t most, const std::string& path) {
	const std::unique_ptr<byteStream> content = unpacked(byteStream::ofText(std::string(packed)), format, path);
	std::string text = content->read(most + 1);
	if(!content->isSound() || text.size() > most) return std::nullopt;
	return text;
}
