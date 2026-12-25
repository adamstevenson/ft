#include "base64.h"

#include "text.h"

#include <algorithm>
#include <cctype>
#include <openssl/evp.h>

std::optional<std::string> base64::decoded(std::string_view text) {
	std::string clean(text);
	std::erase_if(clean, [](unsigned char character) { return isspace(character) != 0; });
	std::replace(clean.begin(), clean.end(), '-', '+');
	std::replace(clean.begin(), clean.end(), '_', '/');
	clean.append((4 - clean.size() % 4) % 4, '=');
	const std::size_t length = clean.size();
	const std::size_t digits = text::trimRight(clean, "=").size();
	const std::size_t padding = length - digits;
	const auto isDigit = [](char character) {
		return isalnum(static_cast<unsigned char>(character)) || character == '+' || character == '/';
	};
	if(padding > 2 || !std::all_of(clean.begin(), clean.begin() + static_cast<std::ptrdiff_t>(digits), isDigit)) {
		return std::nullopt;
	}
	std::string bytes(length / 4 * 3, '\0');
	EVP_DecodeBlock(reinterpret_cast<unsigned char*>(bytes.data()), reinterpret_cast<const unsigned char*>(clean.data()),
		static_cast<int>(length));
	bytes.resize(bytes.size() - padding);
	return bytes;
}

std::string base64::encoded(std::string_view bytes) {
	std::string encoded(4 * ((bytes.size() + 2) / 3) + 1, '\0');
	const int length = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(encoded.data()),
		reinterpret_cast<const unsigned char*>(bytes.data()), static_cast<int>(bytes.size()));
	encoded.resize(static_cast<std::size_t>(length));
	return encoded;
}

std::string base64::encodedForUrl(std::string_view bytes) {
	std::string encoded = base64::encoded(bytes);
	std::replace(encoded.begin(), encoded.end(), '+', '-');
	std::replace(encoded.begin(), encoded.end(), '/', '_');
	return text::trimRight(encoded, "=");
}
