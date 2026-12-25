#include "whitespaceMap.h"

namespace {
	constexpr std::size_t SHOWN_REGIONS = 10;

	// The indentation style of a line's leading whitespace, '' for a line that starts at column 0 or is blank.
	std::string_view indentStyle(std::string_view line) {
		const std::string_view indent = line.substr(0, text::leadingRun(line, " \t"));
		if(indent.empty()) return "";
		if(indent.find('\t') == text::npos) return "spaces";
		if(indent.find(' ') == text::npos) return "tabs";
		return "tabs+spaces";
	}
}

void whitespaceMap::addLinesOf(std::string_view text) {
	while(!text.empty()) {
		const std::size_t newline = text.find('\n');
		if(newline == text::npos) {
			add(text, ending::NONE);
			return;
		}
		const bool isPair = newline > 0 && text[newline - 1] == '\r';
		if(isPair) {
			add(text.substr(0, newline - 1), ending::CRLF);
		} else {
			add(text.substr(0, newline), ending::LF);
		}
		text.remove_prefix(newline + 1);
	}
}

void whitespaceMap::append(const whitespaceMap& later) {
	long long unindented = later.lines;
	if(!later.regions.empty()) unindented = later.regions.front().first - 1;
	if(!regions.empty() && regions.size() <= SHOWN_REGIONS && unindented > 0) regions.back().last = lines + unindented;
	for(region next : later.regions) {
		next.first += lines;
		next.last += lines;
		add(next);
	}
	lines += later.lines;
	hasLf = hasLf || later.hasLf;
	hasCrlf = hasCrlf || later.hasCrlf;
}

std::string whitespaceMap::endings() const {
	if(hasLf && hasCrlf) return "MIXED";
	if(hasCrlf) return "CRLF";
	return "LF";
}

std::string whitespaceMap::regionsText() const {
	const bool isMixed = hasLf && hasCrlf;
	Strings parts;
	for(const region& region : regions) {
		if(parts.size() == SHOWN_REGIONS) {
			parts.push_back("…");
			break;
		}
		std::string part = "L" + std::to_string(region.first);
		if(region.last != region.first) part += "-" + std::to_string(region.last);
		part += " " + std::string(region.style);
		if(isMixed) part += " " + endingName(region.lineEnding);
		parts.push_back(part);
	}
	return text::join(" · ", parts);
}

void whitespaceMap::add(std::string_view line, ending lineEnding) {
	lines++;
	if(lineEnding == ending::LF) hasLf = true;
	if(lineEnding == ending::CRLF) hasCrlf = true;
	const std::string_view style = indentStyle(line);
	if(!style.empty()) {
		add(region{lines, lines, style, lineEnding});
	} else if(!regions.empty()) {
		regions.back().last = lines;
	}
}

void whitespaceMap::add(const region& next) {
	if(!regions.empty() && regions.back().continuesAs(next)) {
		regions.back().last = next.last;
	} else if(regions.size() <= SHOWN_REGIONS) {
		regions.push_back(next);
	}
}

std::string whitespaceMap::endingName(ending lineEnding) {
	if(lineEnding == ending::CRLF) return "CRLF";
	if(lineEnding == ending::LF) return "LF";
	return "none";
}
