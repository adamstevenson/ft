#pragma once
#include <cstddef>
#include <string_view>

// A frame without data that zstd and lz4 files may hold before, between and after the others; pzstd writes one before
// each of its own. It is one of 16 marks, the length of its content, and that content.
namespace skippableFrame {
	constexpr std::size_t HEADER_BYTES = 8;

	bool mayStartWith(char first);
	// Whether these bytes begin with the mark of one.
	bool isAt(std::string_view bytes);
	// The bytes that follow this header.
	std::size_t contentBytes(std::string_view header);
}
