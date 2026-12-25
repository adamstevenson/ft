#include "blockResolver.h"

#include "regex.h"
#include "regexTools.h"

#include <algorithm>
#include <numeric>

namespace {
	const std::string CLASS_HEADER = "~^\\s*(?:[\\w@]+(?:\\([^)]*\\))?\\s+)*"
		"(?:class|interface|trait|enum|struct|impl|module|namespace|object|record|union|extension)"
		"(?:\\s*[{<:]|\\s+[\\w$]|\\s*$)~";
	// A comment, or an attribute or decorator that belongs to what follows it.
	const std::string REMARK = "~^\\s*(?://|/?\\*|#|@\\w|--|\"\"\")~";

	bool isRemark(std::string_view line) {
		return regex::matches(REMARK, line);
	}

	// Whether a line goes on what stands at this indent: written further in, or a bracket that closes it.
	bool isInside(std::string_view line, std::size_t indent) {
		if(lineShape::isBlank(line)) return false;
		return lineShape::indentOf(line) > indent || std::string_view(")]}").find(lineShape::firstOf(line)) != text::npos;
	}
}

lineViews blockResolver::linesOf(std::string_view text) {
	lineViews lines;
	std::size_t at = 0;
	while(at < text.size()) {
		const std::size_t newline = text.find('\n', at);
		if(newline == text::npos) {
			lines.push_back(text.substr(at));
			break;
		}
		std::string_view line = text.substr(at, newline - at);
		if(line.ends_with('\r')) line.remove_suffix(1);
		lines.push_back(line);
		at = newline + 1;
	}
	return lines;
}

std::string blockResolver::patternFromFlag(const std::string& value) {
	const bool isDelimited = value.size() >= 2 && value.front() == '/' && value.back() == '/';
	if(isDelimited) return regexTools::delimit(value.substr(1, value.size() - 2));
	return regexTools::delimit(value);
}

std::size_t blockResolver::findFirstMatch(const lineViews& lines, const std::string& pattern, std::size_t from) {
	const std::size_t lineCount = lines.size();
	for(std::size_t index = from; index < lineCount; index++) {
		if(regex::matches(pattern, lines[index])) return index;
	}
	return text::npos;
}

std::vector<std::size_t> blockResolver::allMatches(const lineViews& lines, const std::string& pattern) {
	std::vector<std::size_t> found;
	std::size_t index = findFirstMatch(lines, pattern);
	while(index != text::npos) {
		found.push_back(index);
		index = findFirstMatch(lines, pattern, index + 1);
	}
	return found;
}

containingBlocks::containingBlocks(const lineViews& lines, const blockStyle& style)
	: lines(lines), style(style), spans(style.all(lines)) {
	std::stable_sort(spans.begin(), spans.end(), [](const lineSpan& left, const lineSpan& right) {
		return left.last - left.first < right.last - right.first;
	});
	findInnermost();
}

lineBlock containingBlocks::around(std::size_t index) {
	if(innermost[index] < spans.size()) {
		const lineSpan& span = spans[innermost[index]];
		return {span.first, span.last, ""};
	}
	// A blank line stands between two paragraphs, which are not one for the lines in them.
	if(lineShape::isBlank(lines[index])) return paragraphAround(index);
	if(!paragraph || index < paragraph->first || index > paragraph->last) paragraph = paragraphAround(index);
	return *paragraph;
}

lineBlock containingBlocks::paragraphAround(std::size_t index) const {
	if(!style.isKnown()) return style.openedAt(lines, index);
	const lineSpan found = paragraphBlocks::around(lines, index);
	return {found.first, found.last, "no block around this line — showing the paragraph"};
}

lineBlock containingBlocks::memberAround(std::size_t index) {
	const lineBlock block = around(index);
	const std::size_t body = bodyOf(block);
	if(index < body || index >= block.last || lineShape::isBlank(lines[index])) return block;
	const std::size_t indent = lineShape::indentOf(lines[index]);
	std::size_t declared = index;
	while(declared < block.last && (isRemark(lines[declared]) || lineShape::isBlank(lines[declared]))) declared++;
	if(declared == block.last) return block;
	// A line further in than its member's first belongs to a value or a list written over several lines.
	const std::size_t memberIndent = std::min(indent, lineShape::indentOf(lines[body]));
	const auto isFurtherIn = [&](std::string_view line) {
		return lineShape::isBlank(line) || lineShape::indentOf(line) > memberIndent;
	};
	while(declared > body && isFurtherIn(lines[declared])) declared--;
	std::size_t first = std::min(index, declared);
	while(first > body && isRemark(lines[first - 1])) first--;
	std::size_t last = std::max(index, style.openedAt(lines, declared).last);
	while(last + 1 < block.last && isInside(lines[last + 1], memberIndent)) last++;
	return {first, last, ""};
}

std::size_t containingBlocks::bodyOf(const lineBlock& block) const {
	const std::size_t none = block.last + 1;
	if(!style.isKnown()) return none;
	std::size_t header = block.first;
	while(header < block.last && isRemark(lines[header])) header++;
	if(!regex::matches(CLASS_HEADER, lines[header])) return none;
	const std::size_t indent = lineShape::indentOf(lines[header]);
	std::size_t body = header + 1;
	while(body < block.last && (lineShape::isBlank(lines[body]) || lineShape::indentOf(lines[body]) <= indent)) body++;
	return body;
}

void containingBlocks::findInnermost() {
	const std::size_t lineCount = lines.size();
	const std::size_t spanCount = spans.size();
	innermost.assign(lineCount, spanCount);
	// Leads from a line that has its span towards the next that has none, so that each line is looked at once.
	std::vector<std::size_t> onwards(lineCount + 1);
	std::iota(onwards.begin(), onwards.end(), std::size_t{0});
	const auto firstWithout = [&onwards](std::size_t line) {
		while(onwards[line] != line) {
			onwards[line] = onwards[onwards[line]];
			line = onwards[line];
		}
		return line;
	};
	for(std::size_t place = 0; place < spanCount; place++) {
		for(std::size_t line = firstWithout(spans[place].first); line <= spans[place].last; line = firstWithout(line)) {
			innermost[line] = place;
			onwards[line] = line + 1;
		}
	}
}
