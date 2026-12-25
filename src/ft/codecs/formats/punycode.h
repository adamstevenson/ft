#pragma once
#include <optional>
#include <string>

// Domain names with characters outside ASCII, "xn--mnchen-3ya.de" for "münchen.de" (RFC 3492).
namespace punycode {
	bool isIn(const std::string& text);
	// Each xn-- label in the text, a name alone or one in a url or an address, as its characters.
	std::optional<std::string> decoded(const std::string& text);
	// Each label with characters outside ASCII, in small letters as names are registered. Nothing for one with a
	// capital outside ASCII or that is too long for a name.
	std::optional<std::string> encoded(const std::string& text);
}
