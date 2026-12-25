#pragma once
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// One way of writing bytes down, by its name. The texts are bytes, so either side may be binary.
struct textCodec {
	using conversion = std::function<std::optional<std::string>(const std::string&)>;

	std::string name;
	// Whether a text that nobody named the format of is one of this; empty for a format a text cannot be told by.
	std::function<bool(const std::string&)> fits;
	// Nothing for a text that is not valid in the format.
	conversion decoded;
	// Nothing for bytes the format cannot hold; empty for a format that is only read.
	conversion encoded;
	// Whether blanks at the ends of a text to decode are a part of it.
	bool isExact = false;
};

using textCodecs = std::vector<textCodec>;

// What compressed data may grow to when a codec unpacks it.
constexpr std::size_t MOST_UNPACKED_BYTES = 268435456;

// The formats ft decode knows, by kind.
namespace codecsOf {
	// base64, base64url, base32, base58, ascii85 and base85.
	textCodecs bases();
	// hex, binary and decimal.
	textCodecs digits();
	// url, form, html, punycode and data.
	textCodecs web();
	// json, escapes and rot13.
	textCodecs strings();
	// qp, mime and uuencode.
	textCodecs mail();
	// php, msgpack and cbor, each read as the JSON of what it holds.
	textCodecs documents();
	// gzip, xz and the other formats of compression.
	textCodecs compressed();
}
