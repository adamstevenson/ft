#include "byteCodec.h"

#include "lz4Block.h"
#include "skippableFrame.h"
#include "xxHash32.h"

#include <algorithm>

// The LZ4 frame format, as the lz4 program writes it: a header, blocks, and a checksum of the content.
namespace {
	constexpr std::string_view MAGIC = "\x04\x22\x4d\x18";
	constexpr std::size_t NUMBER_BYTES = 4;
	constexpr std::size_t CONTENT_SIZE_BYTES = 8;
	// The magic, the flags, and the block size.
	constexpr std::size_t FIRST_HEADER_BYTES = 6;
	constexpr std::size_t FLAGS_AT = 4;
	constexpr std::size_t BLOCK_SIZE_AT = 5;
	constexpr unsigned VERSION = 1;
	constexpr unsigned BLOCKS_ARE_ALONE = 0x20;
	constexpr unsigned BLOCK_CHECKSUMS = 0x10;
	constexpr unsigned CONTENT_SIZE = 0x08;
	constexpr unsigned CONTENT_CHECKSUM = 0x04;
	constexpr unsigned DICTIONARY = 0x01;
	constexpr std::uint32_t BLOCK_IS_STORED = 0x80000000U;
	// Codes 4 to 7 of the header stand for 64 KB to 4 MB.
	constexpr unsigned SMALLEST_BLOCK_CODE = 4;
	constexpr unsigned LARGEST_BLOCK_CODE = 7;

	std::size_t blockBytes(unsigned code) {
		return std::size_t{1} << (8 + 2 * code);
	}

	std::uint32_t numberIn(std::string_view bytes) {
		std::uint32_t number = 0;
		for(std::size_t byte = NUMBER_BYTES; byte > 0; byte--) {
			number = number << 8 | static_cast<std::uint8_t>(bytes[byte - 1]);
		}
		return number;
	}

	std::string numberAsBytes(std::uint32_t number) {
		std::string bytes;
		for(std::size_t byte = 0; byte < NUMBER_BYTES; byte++) bytes += static_cast<char>(number >> 8 * byte & 0xFF);
		return bytes;
	}

	char headerChecksum(std::string_view descriptor) {
		return static_cast<char>(xxHash32::of(descriptor) >> 8 & 0xFF);
	}

	// Moves as much of the text from this place on as there is room for.
	void give(std::string_view text, std::size_t& at, byteCodec::room& output) {
		const std::size_t given = std::min(text.size() - at, output.left);
		text.copy(output.at, given, at);
		at += given;
		output.take(given);
	}

	class lz4Reader : public memberDecoder {
	public:
		lz4Reader() : memberDecoder(MAGIC.front()) { startMember(); }

	protected:
		bool startsMember(char first) const override {
			return memberDecoder::startsMember(first) || skippableFrame::mayStartWith(first);
		}

		void startMember() override {
			next = part::firstHeader;
			wanted = FIRST_HEADER_BYTES;
			text.clear();
			given = 0;
			content = xxHash32();
		}

		progress decode(std::string_view& input, room& output) override {
			while(true) {
				give(text, given, output);
				if(given < text.size()) return progress::going;
				if(next == part::skipped) return skip(input);
				if(next == part::end) return progress::done;
				const std::size_t taken = std::min(wanted - gathered.size(), input.size());
				gathered += input.substr(0, taken);
				input.remove_prefix(taken);
				if(gathered.size() < wanted) return progress::going;
				const bool isGood = readPart(gathered);
				gathered.clear();
				if(!isGood) return failedFor(problemFound);
			}
		}

	private:
		enum class part { firstHeader, restOfHeader, blockSize, block, contentChecksum, end, restOfSkippable, skipped };

		part next = part::firstHeader;
		// The bytes the next part takes, and those of them at hand.
		std::size_t wanted = 0;
		std::string gathered;
		// The text of the last block after what a copy in the next one may reach back to, and how much is given out.
		std::string text;
		std::size_t given = 0;
		std::string header;
		unsigned flags = 0;
		std::size_t largestBlock = 0;
		std::uint32_t blockHead = 0;
		// What is still to come of a skippable frame.
		std::size_t leftToSkip = 0;
		xxHash32 content;
		std::string problemFound;

		bool refuse(const std::string& reason) {
			problemFound = reason;
			return false;
		}

		void expect(part following, std::size_t bytes) {
			next = following;
			wanted = bytes;
		}

		progress skip(std::string_view& input) {
			const std::size_t skipped = std::min(leftToSkip, input.size());
			input.remove_prefix(skipped);
			leftToSkip -= skipped;
			if(leftToSkip > 0) return progress::going;
			return progress::done;
		}

		bool readPart(std::string_view bytes) {
			if(next == part::firstHeader && skippableFrame::isAt(bytes)) return readSkippable(bytes);
			if(next == part::restOfSkippable) return readRestOfSkippable(bytes);
			if(next == part::firstHeader) return readFirstHeader(bytes);
			if(next == part::restOfHeader) return readRestOfHeader(bytes);
			if(next == part::blockSize) return readBlockSize(bytes);
			if(next == part::block) return readBlock(bytes);
			next = part::end;
			if(numberIn(bytes) != content.sum()) return refuse("incorrect content checksum");
			return true;
		}

		bool readSkippable(std::string_view bytes) {
			header = bytes;
			expect(part::restOfSkippable, skippableFrame::HEADER_BYTES - bytes.size());
			return true;
		}

		bool readRestOfSkippable(std::string_view bytes) {
			header += bytes;
			leftToSkip = skippableFrame::contentBytes(header);
			next = part::skipped;
			return true;
		}

		bool readFirstHeader(std::string_view bytes) {
			if(!bytes.starts_with(MAGIC)) return refuse("the first bytes are not those of the format");
			header = bytes.substr(FLAGS_AT);
			flags = static_cast<std::uint8_t>(bytes[FLAGS_AT]);
			const unsigned sizeCode = static_cast<std::uint8_t>(bytes[BLOCK_SIZE_AT]) >> 4;
			if(flags >> 6 != VERSION || sizeCode < SMALLEST_BLOCK_CODE || sizeCode > LARGEST_BLOCK_CODE) {
				return refuse("its header is damaged");
			}
			if((flags & DICTIONARY) != 0) return refuse("it needs the dictionary it was compressed with");
			largestBlock = blockBytes(sizeCode);
			std::size_t left = 1;
			if((flags & CONTENT_SIZE) != 0) left += CONTENT_SIZE_BYTES;
			expect(part::restOfHeader, left);
			return true;
		}

		bool readRestOfHeader(std::string_view bytes) {
			header += bytes.substr(0, bytes.size() - 1);
			if(bytes.back() != headerChecksum(header)) return refuse("incorrect header checksum");
			expect(part::blockSize, NUMBER_BYTES);
			return true;
		}

		bool readBlockSize(std::string_view bytes) {
			blockHead = numberIn(bytes);
			if(blockHead == 0) {
				next = part::end;
				if((flags & CONTENT_CHECKSUM) != 0) expect(part::contentChecksum, NUMBER_BYTES);
				return true;
			}
			std::size_t size = blockHead & ~BLOCK_IS_STORED;
			if(size > largestBlock) return refuse("the content is damaged");
			if((flags & BLOCK_CHECKSUMS) != 0) size += NUMBER_BYTES;
			expect(part::block, size);
			return true;
		}

		bool readBlock(std::string_view bytes) {
			if((flags & BLOCK_CHECKSUMS) != 0) {
				const std::string_view checksum = bytes.substr(bytes.size() - NUMBER_BYTES);
				bytes.remove_suffix(NUMBER_BYTES);
				if(numberIn(checksum) != xxHash32::of(bytes)) return refuse("incorrect block checksum");
			}
			if(text.size() > lz4Block::FARTHEST) text.erase(0, text.size() - lz4Block::FARTHEST);
			const std::size_t before = text.size();
			given = before;
			if((blockHead & BLOCK_IS_STORED) != 0) {
				text += bytes;
			} else if(!lz4Block::unpack(bytes, text, largestBlock)) {
				return refuse("the content is damaged");
			}
			content.add(std::string_view(text).substr(before));
			expect(part::blockSize, NUMBER_BYTES);
			return true;
		}
	};

	class lz4Writer : public byteCodec {
	public:
		lz4Writer() {
			const std::string descriptor = {static_cast<char>(VERSION << 6 | BLOCKS_ARE_ALONE | CONTENT_CHECKSUM),
				static_cast<char>(LARGEST_BLOCK_CODE << 4)};
			packed = std::string(MAGIC) + descriptor + headerChecksum(descriptor);
		}

		progress step(std::string_view& input, room& output, bool isLast) override {
			const std::size_t largest = blockBytes(LARGEST_BLOCK_CODE);
			while(true) {
				give(packed, given, output);
				if(given < packed.size()) return progress::going;
				if(isEnded) return progress::done;
				const std::size_t taken = std::min(largest - gathered.size(), input.size());
				gathered += input.substr(0, taken);
				input.remove_prefix(taken);
				if(gathered.size() < largest && !isLast) return progress::going;
				packed.clear();
				given = 0;
				if(!gathered.empty()) addBlock();
				if(isLast && input.empty()) addEnd();
			}
		}

	private:
		std::string gathered;
		std::string packed;
		std::size_t given = 0;
		xxHash32 content;
		bool isEnded = false;

		void addBlock() {
			content.add(gathered);
			const std::string block = lz4Block::packed(gathered);
			if(block.size() < gathered.size()) {
				packed += numberAsBytes(static_cast<std::uint32_t>(block.size())) + block;
			} else {
				packed += numberAsBytes(static_cast<std::uint32_t>(gathered.size()) | BLOCK_IS_STORED) + gathered;
			}
			gathered.clear();
		}

		void addEnd() {
			packed += numberAsBytes(0) + numberAsBytes(content.sum());
			isEnded = true;
		}
	};
}

byteCodecs::made byteCodecs::lz4Decoder() {
	return std::make_unique<lz4Reader>();
}

byteCodecs::made byteCodecs::lz4Encoder() {
	return std::make_unique<lz4Writer>();
}
