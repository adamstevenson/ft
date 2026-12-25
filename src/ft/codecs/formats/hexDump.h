#pragma once
#include <cstddef>
#include <optional>
#include <string>

// The dumps of xxd and of hexdump -C, which ft show writes too.
namespace hexDump {
	// The digits of a dump, without its offsets and its text.
	struct content {
		std::string digits;
		// How many digits a byte has, and their radix: two in hex, or the eight bits of xxd -b.
		std::size_t width;
		int radix;
	};

	// Nothing for a text that is no dump. Fails for one that may hold either kind of digit.
	std::optional<content> readFrom(const std::string& text);
	// Whether the rows start with the seven digits that od and plain hexdump write for an offset. Those are not read.
	bool isOfOd(const std::string& text);
}
