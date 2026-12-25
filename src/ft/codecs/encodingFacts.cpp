#include "encodingFacts.h"

#include "encoding.h"
#include "fail.h"
#include "files.h"
#include "legacyCharset.h"
#include "lineBreaks.h"
#include "orderedMap.h"
#include "regex.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>

using namespace std::string_view_literals;

namespace {
	struct byteOrderMark {
		std::string_view bytes;
		const char* charset;
	};

	// Longest marks first, since the UTF-32LE mark begins with the UTF-16LE one.
	constexpr byteOrderMark MARKS[] = {{"\xFF\xFE\x00\x00"sv, "UTF-32LE"}, {"\x00\x00\xFE\xFF"sv, "UTF-32BE"},
		{encoding::BYTE_ORDER_MARK, "UTF-8"}, {"\xFF\xFE"sv, "UTF-16LE"}, {"\xFE\xFF"sv, "UTF-16BE"}};

	// Controls other than tab and line breaks, then the invisible and direction-changing characters
	// that make text read differently from how it looks, and the spaces and line breaks taken for plain ones.
	const std::string HIDDEN_BYTES = "~[\\x00-\\x08\\x0B\\x0C\\x0E-\\x1F\\x7F]~";
	const std::string HIDDEN_UTF8 = "~[\\x00-\\x08\\x0B\\x0C\\x0E-\\x1F\\x7F]|\\xC2[\\x80-\\xA0\\xAD]"
		"|\\xE2\\x80[\\x80-\\x8F\\xA8-\\xAF]"
		"|\\xE2\\x81[\\x9F\\xA0\\xA6-\\xA9]|\\xE3\\x80\\x80|\\xEF\\xBB\\xBF~";
	constexpr std::size_t SHOWN_HIDDEN = 6;
	const std::string DAMAGED_UTF8 = "UTF-8 with stray bytes";
	// A character found more often than this is given its first place only.
	constexpr long long MOST_PLACES = 8;

	struct namedCharacter {
		char32_t code;
		const char* name;
	};

	constexpr namedCharacter NAMES[] = {{0x00, "NUL"}, {0x07, "BEL"}, {0x08, "BACKSPACE"}, {0x0B, "VERTICAL TAB"},
		{0x0C, "FORM FEED"},
		{0x1B, "ESCAPE"}, {0x7F, "DELETE"}, {0xA0, "NO-BREAK SPACE"}, {0xAD, "SOFT HYPHEN"},
		{0x2000, "EN QUAD"}, {0x2001, "EM QUAD"}, {0x2002, "EN SPACE"}, {0x2003, "EM SPACE"},
		{0x2004, "THREE-PER-EM SPACE"}, {0x2005, "FOUR-PER-EM SPACE"}, {0x2006, "SIX-PER-EM SPACE"},
		{0x2007, "FIGURE SPACE"}, {0x2008, "PUNCTUATION SPACE"}, {0x2009, "THIN SPACE"}, {0x200A, "HAIR SPACE"},
		{0x200B, "ZERO WIDTH SPACE"},
		{0x200C, "ZERO WIDTH NON-JOINER"}, {0x200D, "ZERO WIDTH JOINER"},
		{0x200E, "LEFT-TO-RIGHT MARK"}, {0x200F, "RIGHT-TO-LEFT MARK"},
		{0x2028, "LINE SEPARATOR"}, {0x2029, "PARAGRAPH SEPARATOR"}, {0x202F, "NARROW NO-BREAK SPACE"},
		{0x205F, "MEDIUM MATHEMATICAL SPACE"}, {0x2060, "WORD JOINER"}, {0x3000, "IDEOGRAPHIC SPACE"},
		{0xFEFF, "BYTE ORDER MARK"}};

	const byteOrderMark* markOf(std::string_view bytes) {
		for(const byteOrderMark& mark : MARKS) {
			if(text::startsWith(bytes, mark.bytes)) return &mark;
		}
		return nullptr;
	}

	// "line:column", the column counted in characters.
	std::string positionIn(std::string_view text, std::size_t offset) {
		const std::string_view before = text.substr(0, offset);
		const std::string_view column = before.substr(before.rfind('\n') + 1);
		return std::to_string(text::countOf(before, "\n") + 1) + ":" + std::to_string(encoding::length(column) + 1);
	}

	std::string byteText(char byte) {
		return text::format("0x%02X", static_cast<unsigned>(static_cast<unsigned char>(byte)));
	}

	bool isBlank(char character) {
		return character == ' ' || (character >= '\t' && character <= '\r');
	}

	// CRLF, LF, CR, mixed or none.
	std::string kindOf(const lineBreaks& breaks) {
		const long long total = breaks.total();
		if(total == 0) return "none";
		if(breaks.crlf() == total) return "CRLF";
		if(breaks.lf() == total) return "LF";
		if(breaks.cr() == total) return "CR";
		return "mixed";
	}

	// "3 CRLF, 1 LF".
	std::string countsOf(const lineBreaks& breaks) {
		Strings counts;
		if(breaks.crlf() > 0) counts.push_back(std::to_string(breaks.crlf()) + " CRLF");
		if(breaks.lf() > 0) counts.push_back(std::to_string(breaks.lf()) + " LF");
		if(breaks.cr() > 0) counts.push_back(std::to_string(breaks.cr()) + " CR");
		return text::join(", ", counts);
	}

	const std::string LATIN = "~^(?:latin|l)[-_]?(\\d+)$~i";
	const std::string WINDOWS = "~^(?:cp|windows)-?(125\\d)$~i";
	const std::string ISO = "~^iso[-_]?8859[-_](\\d+)$~i";

	// The usual name of the charset a caller names loosely.
	std::string charsetNamed(const std::string& from) {
		static const orderedMap<std::string, std::string> aliases = {{"utf8", "UTF-8"},
			{"sjis", "Shift_JIS"}, {"gbk", "CP936"}};
		// The part of ISO 8859 each Latin number stands for.
		static const orderedMap<std::string, std::string> latinParts = {{"1", "1"}, {"2", "2"}, {"3", "3"},
			{"4", "4"}, {"5", "9"}, {"6", "10"},
			{"7", "13"}, {"8", "14"}, {"9", "15"}, {"10", "16"}};
		std::string name = aliases.get(text::lower(from), text::upper(from));
		if(const auto latin = regex::first(LATIN, from)) name = "ISO-8859-" + latinParts.get((*latin)[1]);
		if(const auto windows = regex::first(WINDOWS, from)) name = "Windows-" + (*windows)[1];
		if(const auto iso = regex::first(ISO, from)) name = "ISO-8859-" + (*iso)[1];
		if(from.empty() || !encoding::knowsCharset(name)) fail("from names a charset ft does not know: '" + from + "'");
		return name;
	}
}

std::string encodingFacts::characterName(char32_t code) {
	for(const namedCharacter& known : NAMES) {
		if(known.code == code) return known.name;
	}
	if((code >= 0x202A && code <= 0x202E) || (code >= 0x2066 && code <= 0x2069)) return "BIDI CONTROL";
	return "CONTROL";
}

std::string encodingFacts::wideMarkOf(const std::string& path) {
	if(!files::isFile(path) || !files::isReadable(path)) return "";
	return wideMarkIn(files::readPart(path, 0, 4).value_or(""));
}

std::string encodingFacts::wideMarkIn(std::string_view head) {
	const byteOrderMark* mark = markOf(head);
	if(mark == nullptr || mark->charset == "UTF-8"sv) return "";
	return mark->charset;
}

std::string encodingFacts::readableText(std::string bytes) {
	if(wideMarkIn(bytes).empty()) return bytes;
	return ofBytes(std::move(bytes)).toUtf8("").bytes;
}

encodingFacts encodingFacts::ofBytes(std::string bytes) {
	encodingFacts facts;
	facts.content = std::move(bytes);
	if(const byteOrderMark* mark = markOf(facts.content)) {
		facts.bom = mark->charset;
		facts.bodyAt = mark->bytes.size();
	}
	facts.charsetName = facts.detectCharset();
	if(facts.isWide()) {
		facts.decoded = encoding::converted(facts.body(), "UTF-8", facts.bom, &facts.brokenAt).value_or("");
	}
	return facts;
}

encodingFacts encodingFacts::ofFile(const std::string& path) {
	const std::string shown = shownPath::of(path);
	if(!files::isFile(path)) fail("no such file: " + shown);
	if(files::size(path) > SIZE_LIMIT) fail(shown + " is over 64MB; ft encoding reads a file whole");
	std::optional<std::string> bytes = files::read(path);
	if(!bytes) fail("cannot read " + shown + ": " + files::lastProblem());
	return ofBytes(std::move(*bytes));
}

std::string encodingFacts::described() const {
	if(isBinary()) return "binary (NUL bytes), skipped";
	std::string ending = "final newline";
	if(finalNewline() == "no") ending = "no final newline";
	if(finalNewline() == "empty") ending = "empty file";
	return text::join("; ", {charsetText(), bomText(), endingText(), ending, indentText(), hiddenText()});
}

std::string encodingFacts::record() const {
	if(isBinary()) return "binary";
	std::string mark = bom;
	if(mark.empty()) mark = "none";
	return text::join("\t", {charsetName, kindOf(lineBreaks::in(readable())), mark, finalNewline(), indentKind(),
		std::to_string(hiddenCharacters().size())});
}

Strings encodingFacts::problems() const {
	Strings problems;
	if(isBinary()) return problems;
	if(charsetName != "ASCII" && charsetName != "UTF-8") problems.push_back("not UTF-8");
	if(!bom.empty()) problems.push_back("a BOM");
	const std::string ending = kindOf(lineBreaks::in(readable()));
	if(ending != "LF" && ending != "none") problems.push_back(ending + " line endings");
	if(finalNewline() == "no") problems.push_back("no final newline");
	if(indentKind() == "mixed") problems.push_back("mixed indentation");
	if(!hiddenCharacters().empty()) problems.push_back("hidden characters");
	return problems;
}

encodingFacts::conversion encodingFacts::toUtf8(const std::string& from) const {
	if(isWide()) return {decoded, charsetName + " to UTF-8", lossAt(brokenAt, bom)};
	if(isGuess() || (isDamaged() && !from.empty())) {
		const std::string charset = charsetNamed(from);
		std::optional<std::size_t> firstLoss;
		std::string text = encoding::converted(body(), "UTF-8", charset, &firstLoss).value_or("");
		return {std::move(text), charset + " to UTF-8", lossAt(firstLoss, charset)};
	}
	if(isDamaged()) return {content, "", lossAt(firstStray(), "UTF-8")};
	if(bom == "UTF-8") return {std::string(body()), "UTF-8 BOM removed", ""};
	return {content, "", ""};
}

std::string encodingFacts::lossAt(const std::optional<std::size_t>& place, const std::string& charset) const {
	if(!place) return "";
	Strings shown;
	for(const char byte : body().substr(*place, encoding::unitBytes(charset))) shown.push_back(byteText(byte));
	const std::string before = encoding::converted(body().substr(0, *place), "UTF-8", charset).value_or("");
	return text::join(" ", shown) + " at " + positionIn(before, before.size()) + " is no character of " + charset;
}

std::string_view encodingFacts::readable() const {
	if(isWide()) return decoded;
	return body();
}

std::string encodingFacts::detectCharset() const {
	if(isWide()) return bom;
	const std::string_view bytes = body();
	if(bytes.find('\0') != text::npos) return "binary";
	const auto isHigh = [](char character) { return static_cast<unsigned char>(character) >= 0x80; };
	if(std::none_of(bytes.begin(), bytes.end(), isHigh)) return "ASCII";
	if(encoding::isUtf8(bytes)) return "UTF-8";
	const std::string legacy = legacyCharset::of(bytes);
	if(legacy.empty()) return DAMAGED_UTF8;
	if(legacy == "CP1252") return "Windows-1252";
	return "Latin-1";
}

bool encodingFacts::isDamaged() const {
	return charsetName == DAMAGED_UTF8;
}

std::size_t encodingFacts::firstStray() const {
	std::size_t offset = 0;
	while(const std::size_t length = encoding::characterLength(body(), offset)) offset += length;
	return offset;
}

std::string encodingFacts::charsetText() const {
	if(!isGuess() && !isDamaged()) return charsetName;
	const std::string_view bytes = body();
	const std::size_t offset = firstStray();
	const std::string place = byteText(bytes[offset]) + " at " + positionIn(bytes, offset);
	if(isDamaged()) return charsetName + " (the first is " + place + ")";
	return charsetName + " likely, not UTF-8 (byte " + place + ")";
}

std::string encodingFacts::bomText() const {
	if(bom.empty()) return "no BOM";
	return bom + " BOM";
}

std::string encodingFacts::endingText() const {
	const lineBreaks breaks = lineBreaks::in(readable());
	const std::string kind = kindOf(breaks);
	if(kind == "none") return "no line breaks";
	if(kind == "mixed") return "mixed line endings (" + countsOf(breaks) + ")";
	return kind + " line endings (" + std::to_string(breaks.total()) + ")";
}

std::string encodingFacts::finalNewline() const {
	const std::string_view text = readable();
	if(text.empty()) return "empty";
	if(text.back() == '\n' || text.back() == '\r') return "yes";
	return "no";
}

// A space before a * continues a doc comment, not an indent, and a line of blanks alone is not indented.
encodingFacts::indentCounts encodingFacts::indentation() const {
	const std::string_view text = readable();
	const std::size_t length = text.size();
	indentCounts counts;
	std::size_t line = 0;
	while(line < length) {
		std::size_t at = line;
		if(text[line] == '\t') {
			while(at < length && (text[at] == '\t' || text[at] == ' ')) at++;
			if(at < length && !isBlank(text[at])) counts.tab++;
		} else if(text[line] == ' ') {
			while(at < length && text[at] == ' ') at++;
			if(at < length && text[at] != '*' && !isBlank(text[at])) counts.space++;
		}
		const std::size_t lineEnd = text.find('\n', at);
		if(lineEnd == text::npos) break;
		line = lineEnd + 1;
	}
	return counts;
}

std::string encodingFacts::indentKind() const {
	const indentCounts counts = indentation();
	if(counts.tab > 0 && counts.space > 0) return "mixed";
	if(counts.tab > 0) return "tabs";
	if(counts.space > 0) return "spaces";
	return "none";
}

std::string encodingFacts::indentText() const {
	const indentCounts counts = indentation();
	if(counts.tab > 0 && counts.space > 0) {
		return "mixed indentation (" + std::to_string(counts.tab) + " tab, "
			+ quantity::of(counts.space, "space line", "space lines") + ")";
	}
	if(counts.tab > 0) return "tab indentation (" + quantity::of(counts.tab, "line", "lines") + ")";
	if(counts.space > 0) return "space indentation (" + quantity::of(counts.space, "line", "lines") + ")";
	return "no indentation";
}

// Each kind once, in the order they first appear.
std::vector<encodingFacts::hiddenCharacter> encodingFacts::hiddenCharacters() const {
	const std::string_view text = readable();
	std::string pattern = HIDDEN_UTF8;
	if(isGuess()) pattern = HIDDEN_BYTES;
	std::vector<hiddenCharacter> kinds;
	std::vector<std::string_view> found;
	std::size_t from = 0;
	while(regex::find(pattern, text, found, from)) {
		const std::size_t offset = static_cast<std::size_t>(found[0].data() - text.data());
		from = offset + found[0].size();
		const char32_t code = encoding::codePointAt(found[0], 0);
		auto known = std::find_if(kinds.begin(), kinds.end(),
			[code](const hiddenCharacter& kind) { return kind.code == code; });
		if(known == kinds.end()) known = kinds.insert(kinds.end(), hiddenCharacter{code, 0, {}});
		known->count++;
		if(known->count <= MOST_PLACES) known->places.push_back(positionIn(text, offset));
	}
	return kinds;
}

std::string encodingFacts::hiddenSummary() const {
	if(hiddenCharacters().empty()) return "";
	return hiddenText();
}

std::string encodingFacts::hiddenText() const {
	const std::vector<hiddenCharacter> kinds = hiddenCharacters();
	if(kinds.empty()) return "no hidden characters";
	Strings parts;
	for(const hiddenCharacter& kind : kinds) {
		if(parts.size() == SHOWN_HIDDEN) break;
		const std::string name = text::format("U+%04X ", static_cast<unsigned>(kind.code)) + characterName(kind.code);
		if(kind.count == 1) {
			parts.push_back(name + " at " + kind.places[0]);
		} else if(kind.count <= MOST_PLACES) {
			parts.push_back(name + " " + std::to_string(kind.count) + " times at " + text::join(" ", kind.places));
		} else {
			parts.push_back(name + " " + std::to_string(kind.count) + " times, first at " + kind.places[0]);
		}
	}
	if(kinds.size() > SHOWN_HIDDEN) {
		parts.push_back(quantity::of(kinds.size() - SHOWN_HIDDEN, "more kind", "more kinds"));
	}
	return "hidden characters: " + text::join(", ", parts);
}
