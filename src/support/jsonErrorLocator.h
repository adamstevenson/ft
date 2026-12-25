#pragma once
#include <optional>
#include <string>
#include <string_view>

// Where text the JSON parser refused stops being JSON. The parser names no position, so this walks the grammar
// itself, and only on the failure path.
class jsonErrorLocator {
public:
	struct problem {
		std::size_t offset;
		std::string reason;
		// Where the offset is, both from 1; the column counts characters.
		std::size_t line = 1;
		std::size_t column = 1;
		// The offset at which that line starts.
		std::size_t lineStart = 0;

		// "line 3, column 3: expected , or } after a member, found '\"'"
		std::string text() const;
	};

	// Nothing when the grammar holds.
	static std::optional<problem> find(std::string_view text);
	// The problem as text(), or what the parser said of a text in which the grammar holds.
	static std::string explained(std::string_view text, const std::string& parserReason);
};
