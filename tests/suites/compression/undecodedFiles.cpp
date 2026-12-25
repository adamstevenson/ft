// Compressed files that cannot be read as text, and the reason that is given.
#include "testCase.h"

#include <string_view>

namespace {
	using namespace std::string_view_literals;

	constexpr int BLOCK_BYTES = 131072;
	constexpr std::string_view ZSTD_START = "\x28\xB5\x2F\xFD"sv;

	// Six bytes of text in a frame that asks for a window of 2 GB.
	std::string withLargeWindow() {
		return std::string(ZSTD_START) + std::string("\x00\xA8\x31\x00\x00hello\n"sv);
	}

	// Blocks that each stand for 128 KB of one letter.
	std::string ofLength(int blocks) {
		std::string frame = std::string(ZSTD_START) + std::string("\x00\x38"sv);
		for(int block = 1; block <= blocks; block++) {
			unsigned header = (static_cast<unsigned>(BLOCK_BYTES) << 3) | 2U;
			if(block == blocks) header |= 1U;
			for(int byte = 0; byte < 3; byte++) frame += static_cast<char>(header >> (8 * byte));
			frame += 'a';
		}
		return frame;
	}

	void reasons(testCase& test) {
		test.write("held/window.zst", withLargeWindow());
		test.write("held/long.zst", ofLength(2049));
		test.write("held/cut.zst", ofLength(2).substr(0, 12));
		const std::vector<std::pair<std::string, std::string>> damages = {
			{"held/window.zst", "does not decompress: Frame requires too much memory for decoding"},
			{"held/long.zst", "holds over 256MB of text"},
			{"held/cut.zst", "does not decompress: "}};
		for(const auto& [name, damage] : damages) {
			const programAnswer shown = test.ft({"show", name});
			test.check("show gives the reason for " + name, shown.exit == 1
				&& shown.complains(name + " is zstd-compressed but " + damage) && !shown.complains("corrupt, truncated"),
				shown.all());
			test.answers("and so does a walk", test.ft({"grep", "-r", "hello", "held"}), 2, name + " (" + damage);
		}
	}
}

const testGroup GROUP("compression", {{"reasons for undecoded files", reasons}});
