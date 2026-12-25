#include "tagScanner.h"

#include <algorithm>
#include <cctype>
#include <utility>
#include <vector>

namespace {
	const std::string CDATA_END = "]]>";
	// What is no element, by the marks it stands between.
	const std::vector<std::pair<std::string, std::string>> MARKS = {
		{"<!--", "-->"}, {"<![CDATA[", CDATA_END}, {"<?", "?>"}};

	bool startsName(char character) {
		const auto byte = static_cast<unsigned char>(character);
		return std::isalpha(byte) != 0 || character == '_' || byte >= 0x80;
	}

	// The name that stands at a place, in lower case; '' for none.
	std::string nameAt(std::string_view line, std::size_t at) {
		if(at >= line.size() || !startsName(line[at])) return "";
		const std::size_t end = std::min(line.find_first_of(" \t\r/>\"'=<", at), line.size());
		return text::lower(line.substr(at, end - at));
	}

	// Whether a quote opens a value here. In title=it's it is a letter of the value.
	bool opensValue(std::string_view line, std::size_t at) {
		if(line[at] != '"' && line[at] != '\'') return false;
		return at == 0 || std::isalnum(static_cast<unsigned char>(line[at - 1])) == 0;
	}
}

void tagScanner::readLine(std::string_view line, listener& told, std::size_t at) {
	while(at < line.size()) {
		if(isInTag) {
			at = readTag(line, at, told);
		} else if(!mark.empty()) {
			at = readToMark(line, at, told);
		} else if(!rawName.empty()) {
			at = readRaw(line, at);
		} else {
			at = readContent(line, at, told);
		}
	}
	lineNumber++;
}

bool tagScanner::isAlike(const tagScanner& other) const {
	return isInTag == other.isInTag && quote == other.quote && mark == other.mark && rawName == other.rawName
		&& (!isInTag || current.name == other.current.name);
}

std::size_t tagScanner::readContent(std::string_view line, std::size_t at, listener& told) {
	at = line.find('<', at);
	if(at == text::npos) return at;
	const std::string_view rest = line.substr(at);
	if(rest.starts_with("</")) return readClosingTag(line, at, told);
	current = piece();
	current.start = {lineNumber, at};
	for(const auto& [opening, ending] : MARKS) {
		if(!rest.starts_with(opening)) continue;
		mark = ending;
		return at + opening.size();
	}
	current.name = nameAt(line, at + 1);
	isInTag = !current.name.empty() || rest.starts_with("<!");
	return at + 1 + current.name.size();
}

std::size_t tagScanner::readTag(std::string_view line, std::size_t at, listener& told) {
	for(; at < line.size(); at++) {
		const char character = line[at];
		if(quote != '\0') {
			if(character == quote) quote = '\0';
		} else if(opensValue(line, at)) {
			quote = character;
		} else if(character == '>' || (character == '[' && current.name.empty())) {
			endTag(told, at > 0 && line[at - 1] == '/', {lineNumber, at + 1});
			return at + 1;
		}
	}
	return text::npos;
}

std::size_t tagScanner::readClosingTag(std::string_view line, std::size_t at, listener& told) {
	std::size_t end = line.find('>', at);
	if(end == text::npos) end = line.size() - 1;
	told.closed(nameAt(line, at + 2), {lineNumber, at}, {lineNumber, end + 1});
	return end + 1;
}

std::size_t tagScanner::readToMark(std::string_view line, std::size_t at, listener& told) {
	at = line.find(mark, at);
	if(at == text::npos) return at;
	at += mark.size();
	const bool isContent = mark == CDATA_END;
	mark.clear();
	current.end = {lineNumber, at};
	if(!isContent) told.passed(current);
	return at;
}

std::size_t tagScanner::readRaw(std::string_view line, std::size_t at) {
	at = line.find("</", at);
	while(at != text::npos && nameAt(line, at + 2) != rawName) at = line.find("</", at + 2);
	if(at != text::npos) rawName.clear();
	return at;
}

void tagScanner::endTag(listener& told, bool isSelfClosing, place end) {
	isInTag = false;
	current.contentStart = end;
	current.contentEnd = end;
	current.end = end;
	if(current.name.empty() || isSelfClosing || text::isOneOf(current.name, names.voids)) {
		told.passed(current);
		return;
	}
	if(text::isOneOf(current.name, names.raw)) rawName = current.name;
	told.opened(std::move(current));
}
