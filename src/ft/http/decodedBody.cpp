#include "decodedBody.h"

#include "encoding.h"
#include "encodingFacts.h"
#include "httpBodyView.h"
#include "orderedMap.h"
#include "regex.h"
#include "text.h"

#include <optional>

namespace {
	// A page names its charset within this much of its start.
	constexpr std::size_t META_BYTES = 1024;
	const std::string HEADER_CHARSET = "~;\\s*charset\\s*=\\s*[\"']?([^\\s\"';]+)~i";
	const std::string META_CHARSET = "~<meta\\b[^>]*\\bcharset\\s*=\\s*[\"']?([\\w:.-]+)~i";

	// What browsers take a name for: the larger charset, whose characters the pages that give the name hold too.
	const orderedMap<std::string, std::string> BROWSER_CHARSETS = {{"iso-8859-1", "CP1252"}, {"iso8859-1", "CP1252"},
		{"iso_8859-1", "CP1252"}, {"latin1", "CP1252"}, {"l1", "CP1252"}, {"ascii", "CP1252"}, {"us-ascii", "CP1252"},
		{"x-cp1252", "CP1252"}, {"iso-8859-9", "CP1254"}, {"latin5", "CP1254"}, {"iso-8859-11", "CP874"},
		{"tis-620", "CP874"}, {"gb2312", "GBK"}, {"gb_2312-80", "GBK"}, {"x-gbk", "GBK"}, {"shift_jis", "CP932"},
		{"shift-jis", "CP932"}, {"sjis", "CP932"}, {"x-sjis", "CP932"}, {"euc-kr", "CP949"},
		{"ks_c_5601-1987", "CP949"}};
	// These write every character in bytes of ASCII, so a body in one passes for UTF-8.
	const std::string ASCII_BYTES = "~^(?:iso-2022-|hz-gb-2312$)~";

	std::string namedBy(const std::string& pattern, const std::string& text) {
		const std::optional<regex::match> found = regex::first(pattern, text);
		if(!found) return "";
		return text::lower((*found)[1]);
	}

	// The first charset named that the body can be in: servers name UTF-8 by default, for bodies that are not.
	std::string charsetOf(const std::string& body, const std::string& contentType) {
		const std::string head = body.substr(0, META_BYTES);
		for(const std::string& charset : {encodingFacts::wideMarkIn(body), namedBy(HEADER_CHARSET, contentType),
			namedBy(META_CHARSET, head)}) {
			if(charset.empty() || charset == "utf-8" || charset == "utf8") continue;
			const std::string meant = BROWSER_CHARSETS.get(charset, charset);
			if(encoding::knowsCharset(meant)) return meant;
			if(encoding::knowsCharset(charset)) return charset;
		}
		return "";
	}

	bool isMarked(const std::string& body) {
		return text::startsWith(body, encoding::BYTE_ORDER_MARK);
	}
}

decodedBody decodedBody::of(const std::string& body, const std::string& contentType) {
	const std::string charset = charsetOf(body, contentType);
	const bool isUtf8 = isMarked(body) || !regex::matches(ASCII_BYTES, charset);
	if(isUtf8 && httpBodyView::isText(body)) return {std::string(encoding::withoutMark(body)), ""};
	if(charset.empty()) return {body, ""};
	const std::string text(encoding::withoutMark(encoding::converted(body, "UTF-8", charset).value_or("")));
	if(!httpBodyView::isText(text)) return {body, ""};
	return {text, charset};
}
