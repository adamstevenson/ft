#include "httpBodyView.h"

#include "encoding.h"
#include "exactNumbers.h"
#include "ftReport.h"
#include "htmlText.h"
#include "jsonLayout.h"
#include "regex.h"
#include "wording.h"

#include <optional>
#include <set>
#include <string_view>

namespace {
	// Tags that end a line of page text, so a compare can line two pages up.
	const std::set<std::string, std::less<>> BLOCK_TAGS = {"p", "div", "h1", "h2", "h3", "h4", "h5", "h6", "li", "ul", "ol",
		"tr", "td", "th", "table", "br", "hr", "section", "article", "header", "footer", "nav", "main", "aside", "form",
		"blockquote", "pre", "dt", "dd"};
	// Tags that stand within a word, as in H<sub>2</sub>O.
	const std::set<std::string, std::less<>> INLINE_TAGS = {"span", "b", "i", "em", "strong", "code", "kbd", "samp", "var",
		"mark", "small", "sub", "sup", "u", "s", "font", "abbr", "wbr"};
	const std::string TITLE = "~<title[^>]*>(.*?)</title\\s*>~is";
	const std::string WHITESPACE = "~[\\s\\x{00A0}]+~u";
	constexpr Json::Style INDENTED = {.pretty = true, .bareSlashes = true, .bareUnicode = true,
		.keepsZeroFraction = true};
	constexpr std::string_view TAG_BLANKS = " \t\n\f\r";
	constexpr std::string_view NAME_ENDS = " \t\n\f\r/>";
	constexpr std::string_view LETTERS = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
	// Quotes that lead nowhere are looked through for this many bytes of a page. After that each tag ends at its first >,
	// so a page made of them takes no longer than another.
	constexpr std::size_t MOST_LOST_BYTES = 67108864;

	// Finds the tags of a page. A plain search, as PCRE gives up on a long one.
	class tagSearch {
	public:
		explicit tagSearch(std::string_view markup) : markup(markup) {}

		// The offset after the tag that starts with this <; npos when it is text.
		std::size_t endOf(std::size_t start) {
			const std::string_view first = markup.substr(start + 1, 1);
			if(first.empty() || !(text::contains(LETTERS, first) || text::contains("/!?", first))) return text::npos;
			if(firstClose != text::npos && firstClose <= start) firstClose = markup.find('>', start);
			if(firstClose == text::npos) return text::npos;
			if(lostBytes < MOST_LOST_BYTES) {
				const std::size_t end = endPastValues(start);
				if(end != text::npos) return end;
			}
			return firstClose + 1;
		}

	private:
		std::string_view markup;
		// The first > after the last < asked for; npos once there is none, so no later tag looks for it again.
		std::size_t firstClose = 0;
		std::size_t lostBytes = 0;

		// Passes over a > in a quoted value. npos when a quote is never closed, or closed only by one that opens another
		// value, which the text after it tells.
		std::size_t endPastValues(std::size_t start) {
			std::size_t at = markup.find_first_of("=>", start);
			while(at != text::npos && markup[at] == '=') {
				const std::size_t value = markup.find_first_not_of(TAG_BLANKS, at + 1);
				if(value == text::npos) return lost(start, markup.size());
				std::size_t end = markup.find_first_of(" \t\n\f\r>", value);
				if(markup[value] == '"' || markup[value] == '\'') {
					end = markup.find(markup[value], value + 1);
					if(end == text::npos) return lost(start, markup.size());
					end++;
					if(!text::contains(NAME_ENDS, markup.substr(end, 1))) return lost(start, end);
				}
				at = markup.find_first_of("=>", end);
			}
			if(at == text::npos) return lost(start, markup.size());
			return at + 1;
		}

		std::size_t lost(std::size_t start, std::size_t reached) {
			lostBytes += reached - start;
			return text::npos;
		}
	};

	// What stands for a tag, given from its < to its >.
	std::string_view inPlaceOf(std::string_view tag, std::string_view forBlock) {
		tag.remove_prefix(1);
		if(tag.starts_with('/')) tag.remove_prefix(1);
		const std::string name = text::lower(tag.substr(0, tag.find_first_of(NAME_ENDS)));
		if(INLINE_TAGS.contains(name)) return "";
		if(BLOCK_TAGS.contains(std::string_view(name).substr(0, name.find_first_of("-:.")))) return forBlock;
		return " ";
	}

	// The text between the tags, with this for each that ends a line.
	std::string withoutTags(std::string_view markup, std::string_view forBlock) {
		tagSearch tags(markup);
		std::string text;
		std::size_t copied = 0;
		std::size_t start = markup.find('<');
		while(start != text::npos) {
			const std::size_t end = tags.endOf(start);
			if(end == text::npos) {
				start = markup.find('<', start + 1);
				continue;
			}
			text.append(markup, copied, start - copied);
			text.append(inPlaceOf(markup.substr(start, end - start), forBlock));
			copied = end;
			start = markup.find('<', end);
		}
		return text.append(markup, copied);
	}

	// A page has text or a tag at its start, so only JSON that a server calls HTML begins so and is valid.
	std::optional<Json> jsonSentAsPage(const std::string& body) {
		const std::size_t first = body.find_first_not_of(" \t\r\n");
		if(first == text::npos || (body[first] != '{' && body[first] != '[')) return std::nullopt;
		Json::Parsed decoded = exactNumbers::parsed(body);
		if(!decoded.isValid()) return std::nullopt;
		return std::move(decoded.value);
	}

	Strings jsonLines(const Json& value) {
		return text::split("\n", exactNumbers::restored(value.encoded(INDENTED).value_or("")));
	}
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
		const std::optional<Json> json = jsonSentAsPage(body);
		if(json) {
			writeUnder("body, JSON, sent as " + mediaType + ", an object to a line where it fits:\n",
				jsonLayout::of(*json, display.maxJson));
			return;
		}
		writeHtml(body, display.maxBody);
		return;
	}
	writeClipped("body:\n", body, display.maxBody);
}

Strings httpBodyView::textLines(const std::string& body, const std::string& mediaType) {
	if(isJson(mediaType)) {
		const Json::Parsed decoded = exactNumbers::parsed(body);
		if(decoded.isValid()) return jsonLines(decoded.value);
	}
	if(isHtml(mediaType)) {
		const std::optional<Json> json = jsonSentAsPage(body);
		if(json) return jsonLines(*json);
		return htmlLines(body);
	}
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
	for(const std::string& block : text::split("\n", withoutTags(htmlText::visibleMarkup(html), "\n"))) {
		const std::string text = text::trim(regex::replace(WHITESPACE, " ", htmlText::decoded(block)));
		if(!text.empty()) lines.push_back(text);
	}
	return lines;
}

std::string httpBodyView::plainText(const std::string& markup) {
	const std::string decoded = htmlText::decoded(withoutTags(markup, " "));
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
