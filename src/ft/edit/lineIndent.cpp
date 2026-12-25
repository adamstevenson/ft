#include "lineIndent.h"

std::optional<std::string_view> lineIndent::before(std::string_view text, std::size_t offset) {
	const std::string_view passed = text.substr(0, offset);
	const std::size_t start = passed.find_last_not_of(BLANKS) + 1;
	if(start > 0 && passed[start - 1] != '\n') return std::nullopt;
	return passed.substr(start);
}
