#include "lz4Block.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {
	// A copy is this long at least, and its length is stored less that.
	constexpr std::size_t SHORTEST_COPY = 4;
	// A length of this much in the token goes on in the bytes after it.
	constexpr std::size_t LONG_LENGTH = 15;
	constexpr std::uint8_t LENGTH_GOES_ON = 255;
	// The format wants the last bytes of a block to be literals, and no copy to start near its end.
	constexpr std::size_t LITERALS_AT_END = 5;
	constexpr std::size_t NO_COPY_AT_END = 12;
	constexpr unsigned TABLE_BITS = 16;

	// Reads a block from its start on; isCutOff once it asked for more than there is.
	class blockReader {
	public:
		explicit blockReader(std::string_view block) : left(block) {}

		bool isAtEnd() const { return left.empty(); }
		bool isCutOff() const { return cutOff; }

		std::size_t byte() {
			const std::string_view next = bytes(1);
			if(next.empty()) return 0;
			return static_cast<std::uint8_t>(next[0]);
		}

		std::string_view bytes(std::size_t count) {
			if(count > left.size()) {
				cutOff = true;
				left = {};
				return {};
			}
			const std::string_view taken = left.substr(0, count);
			left.remove_prefix(count);
			return taken;
		}

		std::size_t length(std::size_t inToken) {
			std::size_t length = inToken;
			if(inToken < LONG_LENGTH) return length;
			std::size_t next = byte();
			length += next;
			while(next == LENGTH_GOES_ON && !cutOff) {
				next = byte();
				length += next;
			}
			return length;
		}

	private:
		std::string_view left;
		bool cutOff = false;
	};

	void addLength(std::string& block, std::size_t length) {
		if(length < LONG_LENGTH) return;
		length -= LONG_LENGTH;
		while(length >= LENGTH_GOES_ON) {
			block += static_cast<char>(LENGTH_GOES_ON);
			length -= LENGTH_GOES_ON;
		}
		block += static_cast<char>(length);
	}

	// The literals, then the copy after them; a copy of length 0 stands for none, at the end of the block.
	void addSequence(std::string& block, std::string_view literals, std::size_t distance, std::size_t copied) {
		std::size_t token = std::min(literals.size(), LONG_LENGTH) << 4;
		if(copied > 0) token |= std::min(copied - SHORTEST_COPY, LONG_LENGTH);
		block += static_cast<char>(token);
		addLength(block, literals.size());
		block += literals;
		if(copied == 0) return;
		block += static_cast<char>(distance & 0xFF);
		block += static_cast<char>(distance >> 8);
		addLength(block, copied - SHORTEST_COPY);
	}

	std::uint32_t fourBytesAt(std::string_view text, std::size_t at) {
		std::uint32_t bytes = 0;
		std::memcpy(&bytes, text.data() + at, sizeof(bytes));
		return bytes;
	}

	std::size_t slotOf(std::uint32_t bytes) {
		constexpr std::uint32_t SPREAD = 2654435761U;
		return bytes * SPREAD >> (32 - TABLE_BITS);
	}

	std::size_t commonLength(std::string_view text, std::size_t earlier, std::size_t at, std::size_t end) {
		std::size_t length = 0;
		while(at + length < end && text[earlier + length] == text[at + length]) length++;
		return length;
	}
}

bool lz4Block::unpack(std::string_view block, std::string& text, std::size_t most) {
	const std::size_t end = text.size() + most;
	blockReader reader(block);
	while(!reader.isAtEnd()) {
		const std::size_t token = reader.byte();
		const std::string_view literals = reader.bytes(reader.length(token >> 4));
		if(reader.isCutOff() || literals.size() > end - text.size()) return false;
		text += literals;
		if(reader.isAtEnd()) return true;
		const std::size_t low = reader.byte();
		const std::size_t distance = low | reader.byte() << 8;
		const std::size_t length = reader.length(token & LONG_LENGTH) + SHORTEST_COPY;
		if(reader.isCutOff() || distance == 0 || distance > text.size() || length > end - text.size()) return false;
		const std::size_t from = text.size() - distance;
		// Byte by byte, as a copy may run into what it has just written.
		for(std::size_t copied = 0; copied < length; copied++) text += text[from + copied];
	}
	return false;
}

std::string lz4Block::packed(std::string_view text) {
	std::string block;
	const std::size_t size = text.size();
	// By the bytes at a place, one more than the last place that had them.
	std::vector<std::uint32_t> seen(std::size_t{1} << TABLE_BITS, 0);
	std::size_t written = 0;
	std::size_t at = 0;
	while(at + NO_COPY_AT_END <= size) {
		const std::uint32_t here = fourBytesAt(text, at);
		std::uint32_t& last = seen[slotOf(here)];
		const std::size_t earlier = last;
		last = static_cast<std::uint32_t>(at + 1);
		const bool isRepeat = earlier > 0 && at - (earlier - 1) <= FARTHEST && fourBytesAt(text, earlier - 1) == here;
		if(!isRepeat) {
			at++;
			continue;
		}
		const std::size_t length = commonLength(text, earlier - 1, at, size - LITERALS_AT_END);
		addSequence(block, text.substr(written, at - written), at - (earlier - 1), length);
		at += length;
		written = at;
	}
	addSequence(block, text.substr(written), 0, 0);
	return block;
}
