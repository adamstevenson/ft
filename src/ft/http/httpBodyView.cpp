#include "httpBodyView.h"

#include "encoding.h"
#include "exactNumbers.h"
#include "ftReport.h"
#include "htmlText.h"
#include "jsonLayout.h"
#include "regex.h"
#include "wording.h"

namespace {
	// Tags that end a line of page text, so a compare can line two pages up.
	const std::string BLOCK_TAG = "~</?(?:p|div|h[1-6]|li|ul|ol|tr|td|th|table|br|hr|"
		"section|article|header|footer|nav|main"
		"|aside|form|blockquote|pre|dt|dd)\\b[^>]*>~i";
	const std::string TAG = "~<[^>]*>~";
	const std::string TITLE = "~<title[^>]*>(.*?)</title\\s*>~is";
	const std::string WHITESPACE = "~[\\s\\x{00A0}]+~u";
	constexpr Json::Style INDENTED = {.pretty = true, .bareSlashes = true, .bareUnicode = true,
		.keepsZeroFraction = true};
}

void httpBodyView::write(const std::string& body, const std::string& mediaType, const httpDisplay& display) {
	if(body.empty()) {
		ftReport::label("body: empty\n");
		return;
	}
	if(!isText(body)) {
		ftReport::label("body: " + byteSize::label(static_cast<long long>(body.size()))
			+ " of binary data, not shown; save keeps it\n");
		return;
	}
	if(isJson(mediaType)) {
		writeJson(body, display);
		return;
	}
	if(isHtml(mediaType) && !display.raw) {
		writeHtml(body, display.maxBody);
		return;
	}
	writeClipped("body:\n", body, display.maxBody);
}

Strings httpBodyView::textLines(const std::string& body, const std::string& mediaType) {
	if(isJson(mediaType)) {
		const Json::Parsed decoded = exactNumbers::parsed(body);
		if(decoded.isValid()) {
			return text::split("\n", exactNumbers::restored(decoded.value.encoded(INDENTED).value_or("")));
		}
	}
	if(isHtml(mediaType)) return htmlLines(body);
	return text::split("\n", text::trimRight(body, "\n"));
}

bool httpBodyView::isText(const std::string& body) {
	return body.find('\0') == text::npos && encoding::isUtf8(body);
}

bool httpBodyView::isJson(const std::string& mediaType) {
	return mediaType == "application/json" || text::endsWith(mediaType, "+json");
}

bool httpBodyView::isHtml(const std::string& mediaType) {
	return mediaType == "text/html" || mediaType == "application/xhtml+xml";
}

void httpBodyView::writeJson(const std::string& body, const httpDisplay& display) {
	const Json::Parsed decoded = exactNumbers::parsed(body);
	if(!decoded.isValid()) {
		writeClipped("body, not valid JSON (" + decoded.problem + "):\n", body, display.maxBody);
		return;
	}
	writeUnder("body, JSON, an object to a line where it fits:\n", jsonLayout::of(decoded.value, display.maxJson));
}

void httpBodyView::writeHtml(const std::string& body, std::size_t limit) {
	std::string heading = title(body);
	if(heading.empty()) heading = "(none)";
	writeClipped("title: " + heading + "\ntext, tags stripped (raw shows the markup):\n",
		plainText(htmlText::visibleMarkup(body)), limit);
}

std::string httpBodyView::title(const std::string& html) {
	const std::optional<regex::match> found = regex::first(TITLE, html);
	if(!found) return "";
	return text::trim(regex::replace(WHITESPACE, " ", htmlText::decoded((*found)[1])));
}

Strings httpBodyView::htmlLines(const std::string& html) {
	Strings lines;
	const std::string heading = title(html);
	if(!heading.empty()) lines.push_back("title: " + heading);
	for(const std::string& block : text::split("\n", regex::replace(BLOCK_TAG, "\n", htmlText::visibleMarkup(html)))) {
		const std::string text = plainText(block);
		if(!text.empty()) lines.push_back(text);
	}
	return lines;
}

std::string httpBodyView::plainText(const std::string& markup) {
	const std::string decoded = htmlText::decoded(regex::replace(TAG, " ", markup));
	return text::trim(regex::replace(WHITESPACE, " ", decoded));
}

void httpBodyView::writeClipped(const std::string& heading, const std::string& text, std::size_t limit) {
	writeUnder(heading, clippedText::of(text::trimRight(text, "\n"), limit));
}

// The heading as a label, the text up to its limit as the data a pipe step reads, then a note of what was cut.
void httpBodyView::writeUnder(const std::string& heading, const clippedText& shown) {
	ftReport::label(heading);
	ftReport::row(shown.kept + "\n", shown.kept + "\n");
	shown.noteLeft("; max_body shows more, save keeps it all");
}
