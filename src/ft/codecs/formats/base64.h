#pragma once
#include <optional>
#include <string>
#include <string_view>

namespace base64 {
	// Either alphabet, padding optional, blanks anywhere; nothing when it is not base64.
	std::optional<std::string> decoded(std::string_view text);
	std::string encoded(std::string_view bytes);
	// In the alphabet for urls and file names, without padding.
	std::string encodedForUrl(std::string_view bytes);
}
