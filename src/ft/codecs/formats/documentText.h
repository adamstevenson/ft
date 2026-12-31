#pragma once
#include "json.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// What a serialized document holds, as JSON.
namespace documentText {
	// A text as it is, one that is not UTF-8 in hex.
	Json ofText(std::string_view text);
	// Bytes that could be anything: as text where they can be read as one, else in hex.
	Json ofBytes(std::string_view bytes);
	// "0x00ff".
	Json inHex(std::string_view bytes);
	// NaN and the infinities, which JSON has no number for, as text.
	Json ofReal(double number);
	Json ofUnsigned(std::uint64_t number);
	// A key of another type as the text of its value; fails for one that cannot be encoded.
	std::string keyOf(const Json& key);

	// Nothing when it holds what JSON cannot, as a text that is not UTF-8 or an infinite number.
	std::optional<std::string> encoded(const Json& document);
}

// Each reads one whole document, nothing when the text is not one.
namespace serialized {
	std::optional<std::string> phpAsJson(const std::string& text);
	std::optional<std::string> msgpackAsJson(const std::string& bytes);
	std::optional<std::string> cborAsJson(const std::string& bytes);
}
