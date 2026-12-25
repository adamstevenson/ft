#pragma once
#include <optional>
#include <string>

// A whole file that arrived with every < and > written &lt; and &gt;. Measured: Sonnet 5 sent PHP files so at four
// efforts, and each was refused and sent whole a second time.
class escapedMarkup {
public:
	// The content with its signs back; nothing unless it starts as a page or a PHP file does, escaped, holds both signs
	// escaped and neither of them bare.
	static std::optional<std::string> decoded(const std::string& content);
};
