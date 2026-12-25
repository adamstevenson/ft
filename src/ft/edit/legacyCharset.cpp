#include "legacyCharset.h"

#include "encoding.h"
#include "fail.h"
#include "files.h"
#include "shownPath.h"
#include "text.h"
#include "toolMentions.h"

#include <algorithm>
#include <unordered_map>

namespace {
	const std::string LATIN1 = "ISO-8859-1";
	const std::string WINDOWS = "CP1252";
	// A larger file is judged by its first this many bytes.
	constexpr std::size_t SNIFF_BYTES = 4194304;
	constexpr std::size_t LONGEST_SEQUENCE = 4;

	bool isOutsideAscii(char character) {
		return static_cast<unsigned char>(character) >= 0x80;
	}

	bool isLatin1Control(char character) {
		return isOutsideAscii(character) && static_cast<unsigned char>(character) <= 0x9F;
	}

	// Of bytes that are not UTF-8 throughout.
	bool isDamagedUtf8(std::string_view bytes) {
		std::size_t characters = 0;
		std::size_t strays = 0;
		std::size_t at = 0;
		while(at < bytes.size()) {
			const std::size_t length = encoding::characterLength(bytes, at);
			if(length == 0) strays++;
			if(length > 1) characters++;
			at += std::max(length, encoding::brokenLength(bytes, at));
		}
		return characters >= strays;
	}

	// The file's first SNIFF_BYTES, cut back to a character start when the file runs on, so a UTF-8 character split
	// by the cut is not mistaken for a stray byte.
	std::string sampleOf(const std::string& path) {
		std::string bytes = files::readPart(path, 0, SNIFF_BYTES).value_or("");
		const std::size_t length = bytes.size();
		if(length < SNIFF_BYTES) return bytes;
		for(std::size_t back = 1; back < LONGEST_SEQUENCE; back++) {
			const unsigned char byte = static_cast<unsigned char>(bytes[length - back]);
			if(byte < 0x80) break;
			if(byte < 0xC0) continue;
			bytes.erase(length - back);
			break;
		}
		return bytes;
	}

	std::string inCharset(std::string_view text, const std::string& charset) {
		return encoding::converted(text, charset, "UTF-8").value_or("");
	}

	// Each character of the text the charset has no byte for, once.
	Strings unencodable(std::string_view text, const std::string& charset) {
		Strings seen;
		Strings missing;
		std::size_t at = 0;
		while(at < text.size()) {
			const std::size_t length = std::max<std::size_t>(encoding::characterLength(text, at), 1);
			const std::string character(text.substr(at, length));
			at += length;
			if(length == 1 || text::isOneOf(character, seen)) continue;
			seen.push_back(character);
			if(legacyCharset::toUtf8(inCharset(character, charset), charset) != character) missing.push_back(character);
		}
		return missing;
	}
}

std::string legacyCharset::of(std::string_view bytes) {
	if(bytes.find('\0') != text::npos || encoding::isUtf8(bytes) || isDamagedUtf8(bytes)) return "";
	if(std::any_of(bytes.begin(), bytes.end(), isLatin1Control)) return WINDOWS;
	return LATIN1;
}

std::string legacyCharset::ofFile(const std::string& path) {
	thread_local std::unordered_map<std::string, std::string> known;
	if(!files::isFile(path)) return "";
	const std::string key = path + '\0' + std::to_string(files::size(path)) + '\0' + std::to_string(files::modified(path));
	const auto found = known.find(key);
	if(found != known.end()) return found->second;
	return known[key] = of(sampleOf(path));
}

bool legacyCharset::isOne(const std::string& encoding) {
	return encoding == LATIN1 || encoding == WINDOWS;
}

bool legacyCharset::changes(std::string_view text) {
	return std::ranges::any_of(text, isOutsideAscii) && encoding::isUtf8(text);
}

std::string legacyCharset::howRead(const std::string& charset) {
	return "not UTF-8, decoded from " + charset;
}

std::string legacyCharset::keptBy(std::string_view bytes) {
	const std::string charset = of(bytes);
	if(charset.empty() || inCharset(toUtf8(bytes, charset), charset) != bytes) return "";
	return charset;
}

std::string legacyCharset::toUtf8(std::string_view bytes, const std::string& charset) {
	return encoding::converted(bytes, "UTF-8", charset).value_or("");
}

std::string legacyCharset::fromUtf8(std::string_view text, const std::string& charset, const std::string& path) {
	const Strings missing = unencodable(text, charset);
	if(!missing.empty()) {
		fail(shownPath::of(path) + " is " + charset + " text, which has no byte for " + text::join(" ", missing)
			+ "; nothing was written. Leave them out"
			+ toolMentions::advice(", or convert the file first with ft_encoding to_utf8=true from=" + charset));
	}
	return inCharset(text, charset);
}

std::string legacyCharset::keptNote(const std::string& charset) {
	return "kept " + charset + ": the file is not UTF-8, so the UTF-8 text sent was written in " + charset;
}
