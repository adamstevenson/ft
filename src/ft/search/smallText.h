#pragma once
#include <optional>
#include <string>

// The text of a file read beside a search, for a note on its answer. Such a look must not take longer than the search,
// so it passes over a large file.
class smallText {
public:
	// What a search reads of the file, decompressed or decoded; nothing for one that is no regular file, binary, not
	// readable, or over 1 MB, stored or as text.
	static std::optional<std::string> of(const std::string& path);
};
