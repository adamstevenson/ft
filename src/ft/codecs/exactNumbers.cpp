#include "exactNumbers.h"

#include "regex.h"
#include "text.h"

namespace {
	// U+FDD0 is no character and is set aside for use inside a program, so a document has no such text of its own.
	constexpr std::string_view MARK = "\xEF\xB7\x90";
	constexpr std::string_view NUMBER_CHARACTERS = "0123456789+-.eE";
	constexpr std::string_view NUMBER_STARTS = "-0123456789";
	const std::string DOCUMENT = "~^\\s*[\\[{]~";
	// A whole number this short is held as it is.
	constexpr std::size_t SHORT_DIGITS = 18;

	// The offset after the string literal that starts here.
	std::size_t endOfString(std::string_view json, std::size_t start) {
		std::size_t at = json.find_first_of("\"\\", start + 1);
		while(at != text::npos && json[at] == '\\') at = json.find_first_of("\"\\", at + 2);
		if(at == text::npos) return json.size();
		return at + 1;
	}

	bool isKept(std::string_view number) {
		const bool isPadded = number[0] == '0' && number.size() > 1;
		if(!isPadded && number.size() <= SHORT_DIGITS && text::isDigits(number)) return true;
		const Json::Parsed read = Json::parse(number);
		return !read.isValid() || read.value.plain() == number;
	}
}

Json::Parsed exactNumbers::parsed(std::string_view json) {
	return Json::parse(marked(json));
}

std::string exactNumbers::restored(std::string_view encoded) {
	const std::string opening = "\"" + std::string(MARK);
	const std::string closing = std::string(MARK) + "\"";
	std::string restored;
	std::size_t copied = 0;
	std::size_t start = encoded.find(opening);
	while(start != text::npos) {
		const std::string_view rest = encoded.substr(start + opening.size());
		const std::string_view number = rest.substr(0, text::leadingRun(rest, NUMBER_CHARACTERS));
		std::size_t end = start + opening.size() + number.size();
		if(text::startsWith(rest.substr(number.size()), closing)) {
			restored.append(encoded, copied, start - copied).append(number);
			end += closing.size();
			copied = end;
		}
		start = encoded.find(opening, end);
	}
	return restored.append(encoded, copied);
}

std::string exactNumbers::pretty(const std::string& text) {
	if(!regex::matches(DOCUMENT, text)) return text;
	const Json::Parsed read = parsed(text);
	if(!read.isValid()) return text;
	return restored(read.value.encoded(Json::PRETTY).value_or(text));
}

std::string exactNumbers::marked(std::string_view json) {
	std::string marked;
	std::size_t copied = 0;
	std::size_t at = 0;
	while(at < json.size()) {
		if(json[at] == '"') {
			at = endOfString(json, at);
			continue;
		}
		if(NUMBER_STARTS.find(json[at]) == text::npos) {
			at++;
			continue;
		}
		const std::string_view number = json.substr(at, text::leadingRun(json.substr(at), NUMBER_CHARACTERS));
		if(!isKept(number)) {
			marked.append(json, copied, at - copied).append("\"").append(MARK).append(number).append(MARK).append("\"");
			copied = at + number.size();
		}
		at += number.size();
	}
	return marked.append(json, copied);
}
