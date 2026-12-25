#include "lineScan.h"

#include "markedLine.h"
#include "patternLiteral.h"
#include "regex.h"

#include <algorithm>
#include <cstring>
#include <map>

bool lineScan::next(std::string_view& line) {
	while(at >= block.size() || !seekNeedle()) {
		if(!nextBlock()) return false;
	}
	const std::size_t end = std::min(block.find('\n', at), block.size());
	line = block.substr(at, end - at);
	lineEnded = end < block.size();
	if(line.ends_with('\r')) line.remove_suffix(1);
	at = end + 1;
	lineCount++;
	return true;
}

bool lineScan::seekNeedle() {
	if(needle.empty()) return true;
	const char* from = block.data() + at;
	const char* end = block.data() + block.size();
	const void* found = memmem(from, block.size() - at, needle.data(), needle.size());
	const char* lineStart = end;
	if(found != nullptr) {
		lineStart = static_cast<const char*>(found);
		while(lineStart > from && lineStart[-1] != '\n') lineStart--;
	}
	lineCount += std::count(from, lineStart, '\n');
	at = static_cast<std::size_t>(lineStart - block.data());
	return found != nullptr;
}

// The whole lines of one read, or the one line that ran over the end of the last read.
bool lineScan::nextBlock() {
	if(stream == nullptr) return false;
	at = 0;
	if(isCarriedDone) carried.clear();
	isCarriedDone = false;
	while(true) {
		if(unread.empty()) unread = stream->chunk();
		if(unread.empty()) {
			block = carried;
			isCarriedDone = true;
			return !carried.empty();
		}
		std::size_t newline = unread.rfind('\n');
		if(!carried.empty()) newline = unread.find('\n');
		if(newline == text::npos) {
			carried += unread;
			unread = {};
			continue;
		}
		block = unread.substr(0, newline + 1);
		unread.remove_prefix(newline + 1);
		if(carried.empty()) return true;
		carried += block;
		block = carried;
		isCarriedDone = true;
		return true;
	}
}

bool lineScan::nextLines(std::string_view& lines) {
	if(!nextBlock()) return false;
	lines = block;
	return true;
}

lineMatcher::lineMatcher(const Strings& patterns) {
	for(const std::string& pattern : patterns) this->patterns.push_back({pattern, patternLiteral::required(pattern)});
	if(patterns.empty()) this->patterns.push_back({"", ""});
}

bool lineMatcher::sought::matches(std::string_view line) const {
	return pattern.empty() || regex::matches(pattern, markedLine::readFor(pattern, line));
}

std::vector<bool> lineMatcher::matchesAmong(const std::vector<std::string_view>& texts) const {
	const std::size_t count = texts.size();
	std::vector<bool> isMatched(count, false);
	for(const sought& pattern : patterns) {
		for(std::size_t index = 0; index < count; index++) {
			if(!isMatched[index]) isMatched[index] = pattern.matches(texts[index]);
		}
	}
	return isMatched;
}

bool lineMatcher::matchesIn(std::string_view text) const {
	for(const sought& pattern : patterns) {
		lineScan lines(text, pattern.needle);
		std::string_view line;
		while(lines.next(line)) {
			if(pattern.matches(line) || regex::lastFailed()) return true;
		}
	}
	return false;
}

void lineMatcher::each(std::string_view text, const visitor& visit) const {
	const taker takeAll = [&](long long number, std::string_view line) {
		visit(number, line);
		return true;
	};
	if(patterns.size() == 1) {
		eachOf(patterns[0], lineScan(text, patterns[0].needle), takeAll);
	} else {
		eachOfAny(text, 0, takeAll);
	}
}

void lineMatcher::each(byteStream& stream, const visitor& visit) const {
	eachWhile(stream, [&](long long number, std::string_view line) {
		visit(number, line);
		return true;
	});
}

void lineMatcher::eachWhile(byteStream& stream, const taker& take) const {
	if(patterns.size() == 1) {
		eachOf(patterns[0], lineScan(stream, patterns[0].needle), take);
		return;
	}
	lineScan blocks(stream, "");
	std::string_view lines;
	long long linesBefore = 0;
	while(blocks.nextLines(lines) && eachOfAny(lines, linesBefore, take)) {
		linesBefore += std::count(lines.begin(), lines.end(), '\n');
	}
}

bool lineMatcher::eachOf(const sought& pattern, lineScan lines, const taker& take) const {
	std::string_view line;
	while(lines.next(line)) {
		if(pattern.matches(line) && !take(lines.number(), line)) return false;
	}
	return true;
}

bool lineMatcher::eachOfAny(std::string_view text, long long linesBefore, const taker& take) const {
	std::map<long long, std::string_view> found;
	for(const sought& pattern : patterns) {
		eachOf(pattern, lineScan(text, pattern.needle), [&](long long number, std::string_view line) {
			found.emplace(number, line);
			return true;
		});
	}
	return std::all_of(found.begin(), found.end(),
		[&](const auto& matched) { return take(linesBefore + matched.first, matched.second); });
}
