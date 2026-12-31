#include "encoding.h"

#include "process.h"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <iconv.h>
#include <mutex>
#include <strings.h>

namespace {
	const iconv_t NOT_KNOWN = reinterpret_cast<iconv_t>(-1);
	constexpr std::size_t CONVERSION_FAILED = static_cast<std::size_t>(-1);
	constexpr std::size_t ASCII_WORD_BYTES = sizeof(std::uint64_t);
	constexpr std::size_t ASCII_BLOCK_BYTES = 64;
	constexpr std::size_t LONGEST_CHARACTER = 4;

	// While the C library loads or lets go of a charset, which it does under a lock that all threads share.
	using charsetsHeld = std::lock_guard<std::recursive_mutex>;

	iconv_t openConverter(const std::string& to, const std::string& from) {
		const charsetsHeld held(process::sharedState());
		return iconv_open(to.c_str(), from.c_str());
	}

	void closeConverter(iconv_t converter) {
		const charsetsHeld held(process::sharedState());
		iconv_close(converter);
	}

	unsigned char byteAt(std::string_view text, std::size_t at) {
		return static_cast<unsigned char>(text[at]);
	}

	// Most text is ASCII, and a word of it is known in one step.
	bool startsAsciiWord(std::string_view text, std::size_t at) {
		if(at + ASCII_WORD_BYTES > text.size()) return false;
		std::uint64_t word = 0;
		std::memcpy(&word, text.data() + at, ASCII_WORD_BYTES);
		return (word & 0x8080808080808080ULL) == 0;
	}

	// Written so that the compiler takes many bytes at a time.
	bool startsAsciiBlock(std::string_view text, std::size_t at) {
		if(at + ASCII_BLOCK_BYTES > text.size()) return false;
		unsigned char seen = 0;
		for(std::size_t index = 0; index < ASCII_BLOCK_BYTES; index++) seen |= byteAt(text, at + index);
		return seen < 0x80;
	}

	bool continues(std::string_view text, std::size_t at) {
		return at < text.size() && (byteAt(text, at) & 0xC0) == 0x80;
	}

	std::size_t announcedLength(unsigned char lead) {
		if(lead < 0x80) return 1;
		if(lead >= 0xC2 && lead <= 0xDF) return 2;
		if(lead >= 0xE0 && lead <= 0xEF) return 3;
		if(lead >= 0xF0 && lead <= 0xF4) return 4;
		return 0;
	}

	// The second byte rules out overlong forms, surrogates and code points past U+10FFFF.
	bool secondFits(unsigned char lead, unsigned char second) {
		if(lead == 0xE0) return second >= 0xA0;
		if(lead == 0xED) return second <= 0x9F;
		if(lead == 0xF0) return second >= 0x90;
		if(lead == 0xF4) return second <= 0x8F;
		return true;
	}

	// The bytes of a character at this offset that are right so far.
	std::size_t validBytes(std::string_view text, std::size_t at) {
		const unsigned char lead = byteAt(text, at);
		const std::size_t announced = announcedLength(lead);
		if(announced < 2) return announced;
		if(!continues(text, at + 1) || !secondFits(lead, byteAt(text, at + 1))) return 1;
		std::size_t valid = 2;
		while(valid < announced && continues(text, at + valid)) valid++;
		return valid;
	}

	// A charset's name is good in any letter case.
	bool isNamed(const std::string& charset, const char* name) {
		return strcasecmp(charset.c_str(), name) == 0;
	}

	bool isNamedUtf8(const std::string& charset) {
		return isNamed(charset, "UTF-8") || isNamed(charset, "UTF8");
	}

	bool isWindows1252(const std::string& charset) {
		return isNamed(charset, "CP1252") || isNamed(charset, "Windows-1252");
	}

	// Windows-1252 gives five bytes no character, and iconv refuses them. They stand for the control characters of the
	// same number, so a file that holds one is converted and back without a loss. '' for anything else iconv refused.
	std::string windowsControl(std::string_view refused, const std::string& to, const std::string& from) {
		if(isWindows1252(from) && isNamedUtf8(to)) return encoding::characterFor(byteAt(refused, 0));
		if(!isNamedUtf8(from) || !isWindows1252(to)) return "";
		const char32_t control = encoding::codePointAt(refused, 0);
		for(const char32_t undefined : {0x81, 0x8D, 0x8F, 0x90, 0x9D}) {
			if(control == undefined) return std::string(1, static_cast<char>(control));
		}
		return "";
	}

	void addReplacement(std::string& converted, const std::string& to) {
		iconv_t converter = openConverter(to, "UTF-8");
		if(converter == NOT_KNOWN) return;
		char mark[] = "?";
		char* source = mark;
		std::size_t sourceLeft = 1;
		char buffer[16];
		char* target = buffer;
		std::size_t targetLeft = sizeof(buffer);
		iconv(converter, &source, &sourceLeft, &target, &targetLeft);
		closeConverter(converter);
		converted.append(buffer, sizeof(buffer) - targetLeft);
	}

	// In a charset that writes an accent after its letter, such as Windows-1258, iconv keeps the last letter back until it
	// is told that the text is over.
	void addHeldBack(iconv_t converter, std::string& converted) {
		char buffer[16];
		char* target = buffer;
		std::size_t room = sizeof(buffer);
		iconv(converter, nullptr, nullptr, &target, &room);
		converted.append(buffer, sizeof(buffer) - room);
	}
}

std::size_t encoding::characterLength(std::string_view text, std::size_t at) {
	const std::size_t announced = announcedLength(byteAt(text, at));
	if(announced == 0 || validBytes(text, at) != announced) return 0;
	return announced;
}

std::string_view encoding::wholeCharacters(std::string_view text) {
	std::size_t start = 0;
	while(start < LONGEST_CHARACTER - 1 && continues(text, start)) start++;
	text.remove_prefix(start);
	const std::size_t mostKept = std::min(text.size(), LONGEST_CHARACTER - 1);
	for(std::size_t kept = 1; kept <= mostKept; kept++) {
		const std::size_t lead = text.size() - kept;
		if(continues(text, lead)) continue;
		if(announcedLength(byteAt(text, lead)) > kept) text.remove_suffix(kept);
		break;
	}
	return text;
}

std::size_t encoding::brokenLength(std::string_view text, std::size_t at) {
	const std::size_t valid = validBytes(text, at);
	if(valid == 0) return 1;
	return valid;
}

std::string_view encoding::withoutMark(std::string_view text) {
	if(text.starts_with(BYTE_ORDER_MARK)) text.remove_prefix(BYTE_ORDER_MARK.size());
	return text;
}

bool encoding::isAscii(std::string_view text) {
	std::size_t at = 0;
	if(text.size() < ASCII_WORD_BYTES) {
		while(at < text.size() && byteAt(text, at) < 0x80) at++;
		return at == text.size();
	}
	while(startsAsciiBlock(text, at)) at += ASCII_BLOCK_BYTES;
	while(startsAsciiWord(text, at)) at += ASCII_WORD_BYTES;
	// The bytes left are fewer than a word, unless the word that starts here is not ASCII.
	return text.size() - at < ASCII_WORD_BYTES && startsAsciiWord(text, text.size() - ASCII_WORD_BYTES);
}

bool encoding::isUtf8(std::string_view text) {
	std::size_t at = 0;
	while(at < text.size()) {
		if(startsAsciiWord(text, at)) {
			at += ASCII_WORD_BYTES;
			while(startsAsciiBlock(text, at)) at += ASCII_BLOCK_BYTES;
			continue;
		}
		const std::size_t length = characterLength(text, at);
		if(length == 0) return false;
		at += length;
	}
	return true;
}

char32_t encoding::codePointAt(std::string_view text, std::size_t at) {
	const std::size_t length = characterLength(text, at);
	if(length == 0) return 0xFFFD;
	char32_t codePoint = byteAt(text, at);
	if(length == 2) codePoint &= 0x1F;
	if(length == 3) codePoint &= 0x0F;
	if(length == 4) codePoint &= 0x07;
	for(std::size_t next = 1; next < length; next++) codePoint = (codePoint << 6) | (byteAt(text, at + next) & 0x3F);
	return codePoint;
}

std::string encoding::characterFor(char32_t codePoint) {
	std::string character;
	const auto add = [&character](char32_t byte) { character += static_cast<char>(byte); };
	if(codePoint < 0x80) {
		add(codePoint);
	} else if(codePoint < 0x800) {
		add(0xC0 | (codePoint >> 6));
		add(0x80 | (codePoint & 0x3F));
	} else if(codePoint < 0x10000) {
		add(0xE0 | (codePoint >> 12));
		add(0x80 | ((codePoint >> 6) & 0x3F));
		add(0x80 | (codePoint & 0x3F));
	} else {
		add(0xF0 | (codePoint >> 18));
		add(0x80 | ((codePoint >> 12) & 0x3F));
		add(0x80 | ((codePoint >> 6) & 0x3F));
		add(0x80 | (codePoint & 0x3F));
	}
	return character;
}

std::size_t encoding::length(std::string_view text) {
	std::size_t count = 0;
	std::size_t at = 0;
	while(at < text.size()) {
		at += brokenLength(text, at);
		count++;
	}
	return count;
}

std::string encoding::lastCharacters(std::string_view text, std::size_t count) {
	const std::size_t total = length(text);
	std::size_t skipped = 0;
	std::size_t at = 0;
	while(skipped + count < total) {
		at += brokenLength(text, at);
		skipped++;
	}
	return std::string(text.substr(at));
}

std::string encoding::scrubbed(std::string_view text) {
	std::string clean;
	std::size_t at = 0;
	while(at < text.size()) {
		const std::size_t length = characterLength(text, at);
		if(length == 0) {
			clean += "\xEF\xBF\xBD";
			at += brokenLength(text, at);
			continue;
		}
		clean += text.substr(at, length);
		at += length;
	}
	return clean;
}

// Asked of iconv, which knows each charset by many names. What a mark at the start adds is in both texts.
std::size_t encoding::unitBytes(const std::string& charset) {
	const std::string one = converted("A", charset, "UTF-8").value_or("");
	const std::string two = converted("AA", charset, "UTF-8").value_or("");
	if(two.size() <= one.size()) return 1;
	return two.size() - one.size();
}

bool encoding::knowsCharset(const std::string& name) {
	iconv_t converter = openConverter("UTF-8", name);
	if(converter == NOT_KNOWN) return false;
	closeConverter(converter);
	return true;
}

std::optional<std::string> encoding::converted(std::string_view text, const std::string& to, const std::string& from,
		std::optional<std::size_t>* firstLoss) {
	iconv_t converter = openConverter(to, from);
	if(converter == NOT_KNOWN) return std::nullopt;
	std::string converted;
	std::string source(text);
	char* next = source.data();
	std::size_t left = source.size();
	// What is passed over where the text is none of from's characters, known from the first such place on. For UTF-8
	// the bytes themselves tell it.
	std::size_t unit = 0;
	const bool isFromUtf8 = isNamedUtf8(from);
	char buffer[16384];
	while(true) {
		char* target = buffer;
		std::size_t room = sizeof(buffer);
		const std::size_t result = iconv(converter, &next, &left, &target, &room);
		converted.append(buffer, sizeof(buffer) - room);
		if(result != CONVERSION_FAILED) break;
		if(errno == E2BIG) continue;
		const bool isCutShort = errno == EINVAL;
		const std::string control = windowsControl(std::string_view(next, left), to, from);
		converted += control;
		if(control.empty()) {
			addReplacement(converted, to);
			if(firstLoss != nullptr && !*firstLoss) *firstLoss = text.size() - left;
		}
		if(isCutShort) break;
		if(unit == 0 && !isFromUtf8) unit = unitBytes(from);
		std::size_t skipped = unit;
		if(isFromUtf8) skipped = brokenLength(std::string_view(next, left), 0);
		skipped = std::min(skipped, left);
		next += skipped;
		left -= skipped;
		if(left == 0) break;
	}
	addHeldBack(converter, converted);
	closeConverter(converter);
	return converted;
}
