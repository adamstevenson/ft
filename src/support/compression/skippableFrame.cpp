#include "skippableFrame.h"

namespace {
	// What follows the first byte of each mark.
	constexpr std::string_view REST_OF_MARK = "\x2a\x4d\x18";
	constexpr std::size_t LENGTH_AT = 4;
}

bool skippableFrame::mayStartWith(char first) {
	return first >= '\x50' && first <= '\x5f';
}

bool skippableFrame::isAt(std::string_view bytes) {
	return !bytes.empty() && mayStartWith(bytes.front()) && bytes.substr(1).starts_with(REST_OF_MARK);
}

std::size_t skippableFrame::contentBytes(std::string_view header) {
	std::size_t length = 0;
	for(std::size_t at = HEADER_BYTES; at > LENGTH_AT; at--) {
		length = length << 8 | static_cast<unsigned char>(header[at - 1]);
	}
	return length;
}
