#include "decodedBody.h"

#include "encoding.h"
#include "encodingFacts.h"
#include "httpBodyView.h"
#include "legacyCharset.h"
#include "orderedMap.h"
#include "regex.h"
#include "text.h"

#include <algorithm>
#include <optional>

namespace {
	// A page names its charset within this much of its start.
	constexpr std::size_t META_BYTES = 1024;
	const std::string HEADER_CHARSET = "~;\\s*charset\\s*=\\s*[\"']?([^\\s\"';]+)~i";
	const std::string XML_CHARSET = "~^(?:\\xEF\\xBB\\xBF)?\\s*<\\?xml\\s[^>]*?\\bencoding\\s*=\\s*[\"']([\\w:.-]+)~i";
	const std::string META_CHARSET = "~<meta\\b[^>]*\\bcharset\\s*=\\s*[\"']?([\\w:.-]+)~i";
	const std::string UTF8 = "utf-8";
	const std::string WINDOWS = "CP1252";

	// What browsers take a name for: the larger charset, whose characters the pages that give the name hold too.
	const orderedMap<std::string, std::string> BROWSER_CHARSETS = {{"iso-8859-1", "CP1252"}, {"iso8859-1", "CP1252"},
		{"iso_8859-1", "CP1252"}, {"latin1", "CP1252"}, {"l1", "CP1252"}, {"ascii", "CP1252"}, {"us-ascii", "CP1252"},
		{"x-cp1252", "CP1252"}, {"iso-8859-9", "CP1254"}, {"latin5", "CP1254"}, {"iso-8859-11", "CP874"},
		{"tis-620", "CP874"}, {"gb2312", "GBK"}, {"gb_2312-80", "GBK"}, {"x-gbk", "GBK"}, {"shift_jis", "CP932"},
		{"shift-jis", "CP932"}, {"sjis", "CP932"}, {"x-sjis", "CP932"}, {"euc-kr", "CP949"},
		{"ks_c_5601-1987", "CP949"}};
	// These write every character in bytes of ASCII, so a body in one passes for UTF-8.
	const std::string ASCII_BYTES = "~^(?:iso-2022-|hz-gb-2312$)~";
	// A body whose own words name one of these is in none, as its words could not be read then. Browsers take UTF-8.
	const std::string WIDE_CHARSET = "~^(?:utf-?(?:16|32)|ucs-?[24])~";
	constexpr std::size_t LONGEST_CHARACTER = 4;

	std::string namedBy(const std::string& pattern, const std::string& text) {
		const std::optional<regex::match> found = regex::first(pattern, text);
		if(!found) return "";
		return text::lower((*found)[1]);
	}

	std::string namedWithin(const std::string& pattern, const std::string& head) {
		const std::string charset = namedBy(pattern, head);
		if(regex::matches(WIDE_CHARSET, charset)) return UTF8;
		return charset;
	}

	// The first charset named that the body can be in: servers name UTF-8 by default, for bodies that are not. UTF8 when
	// no other is named, '' when none is.
	std::string charsetOf(const std::string& body, const std::string& contentType) {
		const std::string head = body.substr(0, META_BYTES);
		bool namesUtf8 = false;
		bool namesOther = false;
		for(const std::string& charset : {encodingFacts::wideMarkIn(body), namedBy(HEADER_CHARSET, contentType),
			namedWithin(XML_CHARSET, head), namedWithin(META_CHARSET, head)}) {
			if(charset.empty()) continue;
			if(charset == UTF8 || charset == "utf8") {
				namesUtf8 = true;
				continue;
			}
			namesOther = true;
			const std::string meant = BROWSER_CHARSETS.get(charset, charset);
			if(encoding::knowsCharset(meant)) return meant;
			if(encoding::knowsCharset(charset)) return charset;
		}
		if(namesUtf8 && !namesOther) return UTF8;
		return "";
	}

	bool isMarked(const std::string& body) {
		return text::startsWith(body, encoding::BYTE_ORDER_MARK);
	}

	// The charset of a body that is not UTF-8 though it says so, '' when it is UTF-8 with damaged places.
	std::string legacyOf(const std::string& body) {
		if(isMarked(body) || legacyCharset::of(body).empty()) return "";
		return WINDOWS;
	}

	std::size_t strayBytes(std::string_view text) {
		std::size_t strays = 0;
		std::size_t at = 0;
		while(at < text.size()) {
			const std::size_t length = encoding::characterLength(text, at);
			const std::size_t broken = encoding::brokenLength(text, at);
			if(length == 0) strays += broken;
			at += std::max(length, broken);
		}
		return strays;
	}

	decodedBody mended(const std::string& body) {
		if(body.find('\0') != text::npos) return {body, ""};
		const std::string charset = legacyOf(body);
		if(charset.empty()) {
			const std::string_view text = encoding::withoutMark(body);
			return {encoding::scrubbed(text), "", strayBytes(text)};
		}
		const std::string text = legacyCharset::toUtf8(body, charset);
		if(text.empty()) return {body, ""};
		return {text, charset};
	}

	// The body without the start of a character of UTF-8 at its end.
	std::string withoutCutCharacter(const std::string& body) {
		const std::size_t last = std::min(body.size(), LONGEST_CHARACTER - 1);
		// The dot keeps the start of these bytes as it is.
		const std::string end = "." + body.substr(body.size() - last);
		return body.substr(0, body.size() - (end.size() - encoding::wholeCharacters(end).size()));
	}

	// In a legacy charset the bytes at the end are characters of their own, so they go only from what is UTF-8 otherwise.
	std::string withWholeEnd(const std::string& body, const std::string& charset) {
		const std::string whole = withoutCutCharacter(body);
		if(charset.empty()) return whole;
		if(charset == UTF8 && legacyOf(whole).empty()) return whole;
		if(encoding::isUtf8(whole) && !encoding::isAscii(whole)) return whole;
		return body;
	}
}

decodedBody decodedBody::of(const std::string& given, const std::string& contentType, bool isCut) {
	const std::string charset = charsetOf(given, contentType);
	std::string body = given;
	if(isCut) body = withWholeEnd(given, charset);
	const bool isUtf8 = isMarked(body) || !regex::matches(ASCII_BYTES, charset);
	if(isUtf8 && httpBodyView::isText(body)) return {std::string(encoding::withoutMark(body)), ""};
	if(charset.empty()) return {body, ""};
	if(charset == UTF8) return mended(body);
	const std::string text(encoding::withoutMark(encoding::converted(body, "UTF-8", charset).value_or("")));
	if(!httpBodyView::isText(text)) return {body, ""};
	return {text, charset};
}
