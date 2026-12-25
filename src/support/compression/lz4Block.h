#pragma once
#include <string>
#include <string_view>

// The blocks an LZ4 frame is made of: runs of literal bytes, each followed by a copy of bytes that came before.
namespace lz4Block {
	// The furthest back a copy reaches.
	constexpr std::size_t FARTHEST = 65535;

	// Adds what the block holds to the text, of which up to most bytes; its copies may reach back into what the text
	// held before. False for a damaged one.
	bool unpack(std::string_view block, std::string& text, std::size_t most);
	std::string packed(std::string_view text);
}
