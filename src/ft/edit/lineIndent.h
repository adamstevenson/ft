#pragma once
#include <optional>
#include <string_view>

// The spaces and tabs a line starts with. An edit that begins behind them leaves them where they are.
class lineIndent {
public:
	static constexpr std::string_view BLANKS = " \t";

	// Those between the start of the line and an offset in it; nothing when other text stands there.
	static std::optional<std::string_view> before(std::string_view text, std::size_t offset);
};
