#include "base64.h"
#include "compression.h"
#include "encodedText.h"
#include "fail.h"
#include "regex.h"
#include "text.h"
#include "textCodec.h"

#include <algorithm>
#include <cctype>
#include <cstdint>

namespace {
	// Possessive where they repeat, since PCRE gives up on a long text it could go back in.
	const std::string BASE64URL = "~^[A-Za-z0-9]*+[-_][A-Za-z0-9_-]*+={0,2}$~";
	const std::string BASE64 = "~^[A-Za-z0-9+/\\s]+={0,2}$~";
	const std::string BASE32 = "~^[A-Z2-7\\s]{8,}+={0,6}$~";
	const std::string BASE58 = "~^[1-9A-HJ-NP-Za-km-z]{10,}+$~";
	const std::string DELIMITED_ASCII85 = "~^<\\~[!-uz\\s]*+\\~>$~";

	constexpr std::string_view BASE32_DIGITS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
	constexpr std::string_view BASE58_DIGITS = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";
	constexpr std::string_view ASCII85_DIGITS = "!\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`"
		"abcdefghijklmnopqrstu";
	constexpr std::string_view BASE85_DIGITS = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
		"!#$%&()*+-;<=>?@^_`{|}~";

	std::string withoutBlanks(std::string_view text) {
		std::string kept(text);
		std::erase_if(kept, [](unsigned char character) { return isspace(character) != 0; });
		return kept;
	}

	bool decodesToText(const std::optional<std::string>& bytes) {
		return bytes && !bytes->empty() && encodedText::isText(*bytes);
	}

	// The first bytes alone are too weak a sign, as two of them are enough for gzip.
	bool isWholeCompressed(const std::string& bytes) {
		const std::string format = compression::formatIn(bytes);
		return !format.empty() && compression::unpackedText(bytes, format, MOST_UNPACKED_BYTES).has_value();
	}

	// Plain words are valid base64 too, so it has to hold text or compressed data, or carry its padding.
	bool isPlausibleBase64(const std::string& text) {
		const std::optional<std::string> bytes = base64::decoded(text);
		if(!bytes || bytes->empty()) return false;
		return text.back() == '=' || encodedText::isText(*bytes) || isWholeCompressed(*bytes);
	}

	std::optional<std::string> base32Bytes(const std::string& text) {
		const std::string digits = text::trimRight(text::upper(withoutBlanks(text)), "=");
		std::string bytes;
		std::uint32_t held = 0;
		int heldBits = 0;
		for(const char character : digits) {
			const std::size_t digit = BASE32_DIGITS.find(character);
			if(digit == text::npos) return std::nullopt;
			held = (held << 5 | static_cast<std::uint32_t>(digit)) & 0xFFF;
			heldBits += 5;
			if(heldBits < 8) continue;
			heldBits -= 8;
			bytes += static_cast<char>(held >> heldBits & 0xFF);
		}
		// A whole digit left over belongs to a text that was cut.
		if(heldBits >= 5) return std::nullopt;
		return bytes;
	}

	std::string base32Of(std::string_view bytes) {
		std::string encoded;
		std::uint32_t held = 0;
		int heldBits = 0;
		for(const char byte : bytes) {
			held = (held << 8 | static_cast<unsigned char>(byte)) & 0xFFF;
			heldBits += 8;
			while(heldBits >= 5) {
				heldBits -= 5;
				encoded += BASE32_DIGITS[held >> heldBits & 31];
			}
		}
		if(heldBits > 0) encoded += BASE32_DIGITS[held << (5 - heldBits) & 31];
		encoded.append((8 - encoded.size() % 8) % 8, '=');
		return encoded;
	}

	// One long number, so the work grows with the square of its length; it is meant for keys and addresses.
	void requireShort(std::size_t size) {
		constexpr std::size_t MOST_BASE58 = 16384;
		if(size <= MOST_BASE58) return;
		fail("base58 is one long number, read and written up to " + std::to_string(MOST_BASE58) + " bytes");
	}

	// The digits of a number in another base, the highest first, a leading zero digit for each one it had.
	std::string inBase(const std::string& digits, int from, int to) {
		std::string converted;
		for(const char digit : digits) {
			int carry = static_cast<unsigned char>(digit);
			for(char& place : converted) {
				carry += static_cast<unsigned char>(place) * from;
				place = static_cast<char>(carry % to);
				carry /= to;
			}
			for(; carry > 0; carry /= to) converted += static_cast<char>(carry % to);
		}
		converted.append(text::leadingRun(digits, std::string_view("\0", 1)), '\0');
		std::reverse(converted.begin(), converted.end());
		return converted;
	}

	std::optional<std::string> base58Bytes(const std::string& text) {
		requireShort(text.size());
		std::string digits;
		for(const char character : text) {
			const std::size_t digit = BASE58_DIGITS.find(character);
			if(digit == text::npos) return std::nullopt;
			digits += static_cast<char>(digit);
		}
		return inBase(digits, 58, 256);
	}

	std::string base58Of(const std::string& bytes) {
		requireShort(bytes.size());
		std::string encoded = inBase(bytes, 256, 58);
		for(char& digit : encoded) digit = BASE58_DIGITS[static_cast<std::size_t>(digit)];
		return encoded;
	}

	// Four bytes as five digits, in one of the two alphabets there are.
	class base85 {
	public:
		// zeros is the one character that stands for four zero bytes, '\0' where there is none.
		base85(std::string_view digits, char zeros) : digits(digits), zeros(zeros) {}

		std::optional<std::string> bytesOf(std::string_view text) const {
			std::string bytes;
			while(!text.empty()) {
				if(zeros != '\0' && text[0] == zeros) {
					bytes.append(GROUP_BYTES, '\0');
					text.remove_prefix(1);
					continue;
				}
				const std::string_view group = text.substr(0, GROUP_DIGITS);
				const std::optional<std::string> held = bytesOfGroup(group);
				if(!held) return std::nullopt;
				bytes += *held;
				text.remove_prefix(group.size());
			}
			return bytes;
		}

		std::string encoded(std::string_view bytes) const {
			std::string text;
			while(!bytes.empty()) {
				const std::string_view group = bytes.substr(0, GROUP_BYTES);
				text += textOfGroup(group);
				bytes.remove_prefix(group.size());
			}
			return text;
		}

	private:
		static constexpr std::size_t GROUP_BYTES = 4;
		static constexpr std::size_t GROUP_DIGITS = 5;
		std::string_view digits;
		char zeros;

		// A short last group is filled with the highest digit, and as many bytes are dropped as digits were added.
		std::optional<std::string> bytesOfGroup(std::string_view group) const {
			if(group.size() < 2) return std::nullopt;
			std::uint64_t number = 0;
			for(std::size_t at = 0; at < GROUP_DIGITS; at++) {
				std::size_t digit = digits.size() - 1;
				if(at < group.size()) digit = digits.find(group[at]);
				if(digit == text::npos) return std::nullopt;
				number = number * digits.size() + digit;
			}
			if(number > UINT32_MAX) return std::nullopt;
			std::string bytes;
			for(int shift = 24; shift >= 0; shift -= 8) bytes += static_cast<char>(number >> shift & 0xFF);
			return bytes.substr(0, group.size() - 1);
		}

		std::string textOfGroup(std::string_view group) const {
			std::uint32_t number = 0;
			for(std::size_t at = 0; at < GROUP_BYTES; at++) {
				number <<= 8;
				if(at < group.size()) number |= static_cast<unsigned char>(group[at]);
			}
			if(number == 0 && zeros != '\0' && group.size() == GROUP_BYTES) return std::string(1, zeros);
			std::string text(GROUP_DIGITS, '\0');
			for(std::size_t at = GROUP_DIGITS; at > 0; at--) {
				text[at - 1] = digits[number % digits.size()];
				number /= static_cast<std::uint32_t>(digits.size());
			}
			return text.substr(0, group.size() + 1);
		}
	};

	const base85 ASCII85(ASCII85_DIGITS, 'z');
	const base85 BASE85(BASE85_DIGITS, '\0');

	std::optional<std::string> ascii85Bytes(const std::string& text) {
		std::string digits = withoutBlanks(text);
		if(text::startsWith(digits, "<~")) digits.erase(0, 2);
		if(text::endsWith(digits, "~>")) digits.resize(digits.size() - 2);
		return ASCII85.bytesOf(digits);
	}
}

textCodecs codecsOf::bases() {
	return {
		{"base64", [](const std::string& text) { return regex::matches(BASE64, text) && isPlausibleBase64(text); },
			base64::decoded, base64::encoded},
		{"base64url", [](const std::string& text) { return regex::matches(BASE64URL, text) && isPlausibleBase64(text); },
			base64::decoded, base64::encodedForUrl},
		{"base32", [](const std::string& text) { return regex::matches(BASE32, text) && decodesToText(base32Bytes(text)); },
			base32Bytes, base32Of},
		{"base58", [](const std::string& text) {
			constexpr std::size_t LONGEST_KEY = 256;
			return text.size() <= LONGEST_KEY && regex::matches(BASE58, text) && decodesToText(base58Bytes(text));
		}, base58Bytes, base58Of},
		{"ascii85", [](const std::string& text) { return regex::matches(DELIMITED_ASCII85, text); }, ascii85Bytes,
			[](const std::string& bytes) { return "<~" + ASCII85.encoded(bytes) + "~>"; }},
		{"base85", nullptr, [](const std::string& text) { return BASE85.bytesOf(withoutBlanks(text)); },
			[](const std::string& bytes) { return BASE85.encoded(bytes); }},
	};
}
