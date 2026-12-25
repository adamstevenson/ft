#include "leadingMark.h"

#include "encoding.h"
#include "regex.h"
#include "text.h"

namespace {
	const std::string WRITTEN_MARK = "~\\\\x\\{0*feff\\}|\\\\xef\\\\xbb\\\\xbf~i";
}

std::size_t leadingMark::lengthIn(std::string_view text) {
	return text.size() - encoding::withoutMark(text).size();
}

bool leadingMark::isNamedIn(std::string_view anchor) {
	return text::contains(anchor, encoding::BYTE_ORDER_MARK);
}

bool leadingMark::isNamedInPattern(std::string_view pattern) {
	return isNamedIn(pattern) || regex::matches(WRITTEN_MARK, pattern);
}
