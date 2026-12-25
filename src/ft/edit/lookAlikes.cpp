#include "lookAlikes.h"

#include "encoding.h"
#include "encodingFacts.h"
#include "text.h"

#include <algorithm>

namespace {
	// Past Unicode, so that a stray byte is no character's look-alike.
	constexpr char32_t STRAY_BYTES = 0x110000;
	constexpr char32_t NOT_SEEN = 0;
	constexpr std::size_t MOST_SHOWN = 240;

	struct namedCharacter {
		char32_t code;
		const char* name;
	};

	constexpr namedCharacter MARKS[] = {{0x2010, "HYPHEN"}, {0x2011, "NON-BREAKING HYPHEN"}, {0x2012, "FIGURE DASH"},
		{0x2013, "EN DASH"}, {0x2014, "EM DASH"}, {0x2015, "HORIZONTAL BAR"}, {0x2212, "MINUS SIGN"},
		{0x2018, "LEFT SINGLE QUOTATION MARK"}, {0x2019, "RIGHT SINGLE QUOTATION MARK"},
		{0x201C, "LEFT DOUBLE QUOTATION MARK"}, {0x201D, "RIGHT DOUBLE QUOTATION MARK"},
		{' ', "a plain space"}, {'"', "a plain quote"}, {'\'', "a plain apostrophe"}, {'-', "a plain hyphen"}};

	bool isWithin(char32_t code, char32_t first, char32_t last) {
		return code >= first && code <= last;
	}

	bool isAscii(std::string_view text) {
		return std::ranges::none_of(text, [](char byte) { return static_cast<unsigned char>(byte) >= 0x80; });
	}

	bool isLookAlike(char32_t code) {
		return lookAlikes::readAs(code) != code;
	}

	// "U+2013 EN DASH", "a plain hyphen".
	std::string nameOf(char32_t code) {
		std::string name;
		for(const namedCharacter& mark : MARKS) {
			if(mark.code == code) name = mark.name;
		}
		if(code < 0x80) return name;
		const char32_t read = lookAlikes::readAs(code);
		if(name.empty() && (read == ' ' || read == NOT_SEEN)) name = encodingFacts::characterName(code);
		return text::trimRight(text::format("U+%04X ", static_cast<unsigned>(code)) + name);
	}

	std::string escaped(char32_t code) {
		return text::format("\\u%04x", static_cast<unsigned>(code));
	}

	// The text as it stands in a JSON string, its look-alikes spelled out.
	std::string inJson(std::string_view text) {
		std::string json;
		std::size_t offset = 0;
		while(offset < text.size()) {
			const lookAlikes::character found = lookAlikes::at(text, offset);
			if(isLookAlike(found.code)) {
				json += escaped(found.code);
			} else if(found.code == '\t') {
				json += "\\t";
			} else {
				if(found.code == '"' || found.code == '\\') json += '\\';
				json += text.substr(offset, found.length);
			}
			offset += found.length;
		}
		return json;
	}

	std::string howToWrite(std::string_view anchorLine, std::string_view fileLine, char32_t code) {
		const lookAlikes::likeRun run = lookAlikes::alike(anchorLine, fileLine);
		if(run.anchorEnd < anchorLine.size() || run.fileEnd > MOST_SHOWN) return ": in the JSON write " + escaped(code);
		return ": in the JSON the file's text is \"" + inJson(fileLine.substr(0, run.fileEnd)) + "\"";
	}
}

lookAlikes::character lookAlikes::at(std::string_view text, std::size_t offset) {
	const std::size_t length = encoding::characterLength(text, offset);
	if(length == 0) return {STRAY_BYTES + static_cast<unsigned char>(text[offset]), 1};
	return {encoding::codePointAt(text, offset), length};
}

char32_t lookAlikes::readAs(char32_t code) {
	if(code < 0x80) return code;
	if(code == 0xA0 || code == 0x202F || code == 0x205F || code == 0x3000 || isWithin(code, 0x2000, 0x200A)) return ' ';
	if(code == 0xAD || code == 0x2060 || code == 0xFEFF || isWithin(code, 0x200B, 0x200F)) return NOT_SEEN;
	if(isWithin(code, 0x2018, 0x201B)) return '\'';
	if(isWithin(code, 0x201C, 0x201F)) return '"';
	if(code == 0x2212 || isWithin(code, 0x2010, 0x2015)) return '-';
	return code;
}

std::string lookAlikes::withPlainSpaces(std::string_view text) {
	if(isAscii(text)) return std::string(text);
	std::string plain;
	std::size_t offset = 0;
	while(offset < text.size()) {
		const character found = at(text, offset);
		const char32_t read = readAs(found.code);
		if(read == ' ') {
			plain += ' ';
		} else if(read != NOT_SEEN || found.code == NOT_SEEN) {
			plain += text.substr(offset, found.length);
		}
		offset += found.length;
	}
	return plain;
}

lookAlikes::likeRun lookAlikes::alike(std::string_view anchor, std::string_view file) {
	likeRun run;
	while(run.anchorEnd < anchor.size() && run.fileEnd < file.size()) {
		const character given = at(anchor, run.anchorEnd);
		const character found = at(file, run.fileEnd);
		const char32_t givenRead = readAs(given.code);
		const char32_t foundRead = readAs(found.code);
		if(givenRead == foundRead) {
			run.anchorEnd += given.length;
			run.fileEnd += found.length;
		} else if(foundRead == NOT_SEEN) {
			run.fileEnd += found.length;
		} else if(givenRead == NOT_SEEN) {
			run.anchorEnd += given.length;
		} else {
			break;
		}
	}
	return run;
}

std::string lookAlikes::words(std::string_view anchorLine, std::string_view fileLine, std::size_t offset) {
	if(offset >= anchorLine.size() || offset >= fileLine.size()) return "";
	const char32_t given = at(anchorLine, offset).code;
	const char32_t found = at(fileLine, offset).code;
	if(isLookAlike(given) && readAs(given) == NOT_SEEN) {
		return "; the anchor has " + nameOf(given) + " there, which is not seen, and the file has not: take it out";
	}
	if(isLookAlike(found) && readAs(found) == NOT_SEEN) {
		return "; the file has " + nameOf(found) + " there, which is not seen, and the anchor has not"
			+ howToWrite(anchorLine, fileLine, found);
	}
	if(readAs(given) != readAs(found)) return "";
	const std::string both = "; the file has " + nameOf(found) + " there where the anchor has " + nameOf(given);
	if(!isLookAlike(found)) return both;
	return both + howToWrite(anchorLine, fileLine, found);
}
