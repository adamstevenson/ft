#include "encodedText.h"
#include "encoding.h"
#include "fail.h"
#include "hash.h"
#include "hexDump.h"
#include "regex.h"
#include "text.h"
#include "textCodec.h"

#include <algorithm>
#include <charconv>

namespace {
	// The shapes of these texts are looked for in loops, as PCRE gives up on a long text of parts that repeat.
	constexpr std::string_view PAIR_SEPARATORS = ": \t\n\v\f\r";
	constexpr std::string_view LIST_SEPARATORS = ",; \t\n\v\f\r";
	constexpr std::string_view BIT_SEPARATORS = ",_ \t\n\v\f\r";
	constexpr std::string_view SEPARATORS = ":-,;{}[]() \t\n\v\f\r";
	constexpr std::size_t SHORTEST_HEX = 4;
	constexpr std::size_t LONGEST_DECIMAL = 7;
	constexpr std::size_t FEWEST_DECIMALS = 4;
	constexpr long long HIGHEST_BYTE = 255;
	constexpr long long HIGHEST_CODE_POINT = 0x10FFFF;

	std::string without(std::string_view text, std::string_view characters) {
		std::string kept(text);
		std::erase_if(kept, [characters](char character) { return characters.find(character) != text::npos; });
		return kept;
	}

	char byteOf(std::string_view digits, int radix) {
		unsigned char byte = 0;
		std::from_chars(digits.data(), digits.data() + digits.size(), byte, radix);
		return static_cast<char>(byte);
	}

	std::string bytesOf(std::string_view digits, std::size_t width, int radix) {
		std::string bytes;
		for(; !digits.empty(); digits.remove_prefix(width)) bytes += byteOf(digits.substr(0, width), radix);
		return bytes;
	}

	// Pairs of hex digits, with separators only after a pair.
	bool isHexPairs(std::string_view text) {
		if(text.size() < SHORTEST_HEX) return false;
		while(!text.empty()) {
			if(text.size() < 2 || !text::isHexDigits(text.substr(0, 2))) return false;
			text.remove_prefix(2);
			text.remove_prefix(text::leadingRun(text, PAIR_SEPARATORS));
		}
		return true;
	}

	void skip(std::string_view& text, std::string_view characters) {
		text.remove_prefix(text::leadingRun(text, characters));
	}

	bool takeIf(std::string_view& text, std::string_view expected) {
		if(!text.starts_with(expected)) return false;
		text.remove_prefix(expected.size());
		return true;
	}

	bool takeHexPrefix(std::string_view& text) {
		return takeIf(text, "0x") || takeIf(text, "0X") || takeIf(text, "\\x");
	}

	// "0x48, 0x65" and "\x48\x65".
	bool isPrefixedHex(std::string_view text) {
		skip(text, "{[( \t\n\v\f\r");
		std::size_t numbers = 0;
		for(; takeHexPrefix(text); numbers++) {
			const std::size_t width = text::leadingRun(text.substr(0, 2), "0123456789abcdefABCDEF");
			if(width == 0) return false;
			text.remove_prefix(width);
			skip(text, LIST_SEPARATORS);
		}
		skip(text, "}])");
		takeIf(text, ";");
		return numbers > 0 && text.empty();
	}

	// "0x48656c6c6f", all the bytes in one number.
	bool isOneHexNumber(std::string_view text) {
		if(!takeIf(text, "0x") && !takeIf(text, "0X")) return false;
		return text.size() >= SHORTEST_HEX && text.size() % 2 == 0 && text::isHexDigits(text);
	}

	bool isBinary(std::string_view text) {
		constexpr std::size_t OCTET = 8;
		if(text.empty()) return false;
		while(!text.empty()) {
			takeIf(text, "0b");
			if(text::leadingRun(text.substr(0, OCTET), "01") < OCTET) return false;
			text.remove_prefix(OCTET);
			skip(text, BIT_SEPARATORS);
		}
		return true;
	}

	// "[104, 101, 108, 108]": numbers with separators between them, enough of them to be no date and no size.
	bool isDecimal(std::string_view text) {
		if(!text.empty() && text::contains("[({", text.substr(0, 1))) text.remove_prefix(1);
		std::size_t numbers = 0;
		bool isSeparated = true;
		while(isSeparated) {
			const std::size_t width = text::leadingRun(text, "0123456789");
			if(width == 0 || width > LONGEST_DECIMAL) return false;
			text.remove_prefix(width);
			numbers++;
			const std::size_t separators = text::leadingRun(text, LIST_SEPARATORS);
			isSeparated = separators > 0;
			text.remove_prefix(separators);
		}
		return numbers >= FEWEST_DECIMALS && (text.empty() || text == "]" || text == ")" || text == "}");
	}

	// "0x1, 0x20": a number of one digit is a byte too. Nothing for several numbers when one has more than two digits,
	// as it does not say in which order its bytes are; a single one may hold them all.
	std::optional<std::string> prefixedDigits(const std::string& text) {
		std::string digits;
		std::size_t longest = 0;
		for(const std::string& number : regex::split("~(?:0[xX]|\\\\x)~", text)) {
			const std::string held = without(number, SEPARATORS);
			if(held.size() == 1) digits += '0';
			digits += held;
			longest = std::max(longest, held.size());
		}
		if(longest > 2 && longest < digits.size()) return std::nullopt;
		return digits;
	}

	// "8:0:27:ab" and "8 0 27 ab": a byte below 16 may be written with one digit. Nothing for a text with a longer
	// group, as its digits are pairs wherever they are parted.
	std::optional<std::string> paddedGroups(std::string_view text) {
		std::string digits;
		std::size_t groups = 0;
		skip(text, SEPARATORS);
		for(; !text.empty(); groups++) {
			const std::size_t width = text::leadingRun(text, "0123456789abcdefABCDEF");
			if(width == 0 || width > 2) return std::nullopt;
			if(width == 1) digits += '0';
			digits += text.substr(0, width);
			text.remove_prefix(width);
			const std::string marks = without(text.substr(0, text::leadingRun(text, SEPARATORS)), "{}[]() \t\n\v\f\r");
			// Between two marks a group is missing.
			if(marks.size() > 1) return std::nullopt;
			skip(text, SEPARATORS);
		}
		if(groups < 2) return std::nullopt;
		return digits;
	}

	std::optional<std::string> hexBytes(const std::string& text) {
		const std::optional<hexDump::content> dump = hexDump::readFrom(text);
		if(dump) return bytesOf(dump->digits, dump->width, dump->radix);
		if(hexDump::isOfOd(text)) {
			fail("this looks like a dump of od or plain hexdump, whose offsets would be taken for bytes; ft reads those "
				"of xxd and hexdump -C");
		}
		std::optional<std::string> digits;
		if(regex::matches("~0[xX]|\\\\x~", text)) {
			digits = prefixedDigits(text);
		} else {
			digits = paddedGroups(text);
			if(!digits) digits = without(text, SEPARATORS);
		}
		if(!digits || !text::isHexDigits(*digits) || digits->size() % 2 != 0) return std::nullopt;
		return bytesOf(*digits, 2, 16);
	}

	bool isHex(const std::string& text) {
		if(isHexPairs(text)) return !hexDump::isOfOd(text);
		return isPrefixedHex(text) || isOneHexNumber(text) || hexDump::readFrom(text).has_value();
	}

	// Several groups of seven digits are characters of ASCII without their first bit, not bytes parted anywhere.
	bool isInSevens(std::string_view text) {
		constexpr std::size_t SEVEN = 7;
		std::size_t groups = 0;
		skip(text, SEPARATORS);
		for(; !text.empty(); groups++) {
			if(text::leadingRun(text, "01") != SEVEN) return false;
			text.remove_prefix(SEVEN);
			skip(text, SEPARATORS);
		}
		return groups > 1;
	}

	// The digits of a number behind 0b, as whole bytes: "110" is 00000110. Several groups are no number to fill up.
	std::string filledNumber(std::string_view text) {
		const std::string digits = without(text, std::string(SEPARATORS) + "_");
		if(digits.empty() || without(text::trimmed(text, SEPARATORS), "_") != digits) return digits;
		return text::padLeft(digits, 8, '0');
	}

	std::optional<std::string> binaryBytes(const std::string& text) {
		if(isInSevens(text)) return std::nullopt;
		const Strings numbers = text::split("0b", text);
		// What stands before the first 0b.
		std::string digits = without(numbers[0], std::string(SEPARATORS) + "_");
		if(digits.size() % 8 != 0) return std::nullopt;
		for(std::size_t at = 1; at < numbers.size(); at++) {
			const std::string number = filledNumber(numbers[at]);
			if(number.empty() || number.size() % 8 != 0) return std::nullopt;
			digits += number;
		}
		if(digits.empty() || digits.find_first_not_of("01") != text::npos) return std::nullopt;
		return bytesOf(digits, 8, 2);
	}

	std::string binaryOf(const std::string& bytes) {
		std::string encoded;
		for(const char byte : bytes) {
			if(!encoded.empty()) encoded += ' ';
			for(int bit = 7; bit >= 0; bit--) encoded += static_cast<char>('0' + (byte >> bit & 1));
		}
		return encoded;
	}

	// Numbers up to 255 are bytes; with one above, each is the number of a character.
	std::optional<std::string> decimalBytes(const std::string& text) {
		std::vector<long long> numbers;
		for(const std::string& number : regex::split("~[\\s,;\\[\\](){}]+~", text, -1, false)) {
			const long long read = text::toInteger(number);
			if(!text::isDigits(number) || read > HIGHEST_CODE_POINT) return std::nullopt;
			numbers.push_back(read);
		}
		if(numbers.empty()) return std::nullopt;
		const bool areBytes = *std::max_element(numbers.begin(), numbers.end()) <= HIGHEST_BYTE;
		std::string bytes;
		for(const long long number : numbers) {
			if(areBytes) {
				bytes += static_cast<char>(number);
			} else {
				bytes += encoding::characterFor(static_cast<char32_t>(number));
			}
		}
		// The halves of UTF-16 pairs have numbers, but are no characters.
		if(!areBytes && !encoding::isUtf8(bytes)) return std::nullopt;
		return bytes;
	}

	std::string decimalOf(const std::string& bytes) {
		std::string encoded;
		for(const char byte : bytes) {
			if(!encoded.empty()) encoded += ' ';
			encoded += std::to_string(static_cast<unsigned char>(byte));
		}
		return encoded;
	}

	// Digits are digits in many a text, so what they stand for has to be text.
	bool holdsText(const textCodec::conversion& decoded, const std::string& text) {
		return encodedText::isText(decoded(text).value_or(std::string(1, '\0')));
	}
}

textCodecs codecsOf::digits() {
	return {
		{"hex", isHex, hexBytes, hash::hexOf},
		{"binary", [](const std::string& text) { return isBinary(text) && holdsText(binaryBytes, text); }, binaryBytes,
			binaryOf},
		{"decimal", [](const std::string& text) { return isDecimal(text) && holdsText(decimalBytes, text); },
			decimalBytes, decimalOf},
	};
}
