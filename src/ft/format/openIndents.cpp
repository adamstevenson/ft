#include "openIndents.h"

#include "regex.h"

#include <algorithm>
#include <iterator>

namespace {
	const std::string END_WORD = "~^\\s*end\\b~";
	// What stands at the indentation of a block's first line without ending it.
	const std::string MIDDLE_WORD = "~^\\s*(?:(?:else|elsif|elseif|when|in|rescue|ensure)\\b|[)\\]}#]|--)~";

	bool isClosingBracket(char character) {
		return character == ')' || character == ']' || character == '}';
	}

	// "- one", or a - alone above what it holds; not the --- between two documents.
	bool isListItem(std::string_view line) {
		if(lineShape::firstOf(line) != '-') return false;
		const std::string_view next = line.substr(lineShape::indentOf(line) + 1, 1);
		return next.empty() || text::contains(text::whitespace, next);
	}

	// Whether a line goes on with a block. A closing bracket ends the header it stands under.
	bool goesOn(openIndents::edge block, std::string_view line) {
		const std::size_t indent = lineShape::indentOf(line);
		if(indent != block.indent) return indent > block.indent;
		return isClosingBracket(lineShape::firstOf(line)) || (isListItem(line) && !block.isItem);
	}
}

void openIndents::open(std::size_t place, edge start) {
	blocks[start].places.push_back(place);
}

void openIndents::closeInnermost() {
	const auto closed = std::prev(blocks.end());
	const auto& [last, places] = closed->second;
	for(const std::size_t place : places) (*found)[place].last = std::max((*found)[place].first, last);
	if(closed != blocks.begin()) {
		block& around = std::prev(closed)->second;
		around.last = std::max(around.last, last);
	}
	blocks.erase(closed);
}

void openIndents::closeAll() {
	while(!blocks.empty()) closeInnermost();
}

void openIndents::goOn(std::size_t index) {
	if(!blocks.empty()) blocks.rbegin()->second.last = index;
}

void openIndents::goOnFurtherOut(std::size_t indent, std::size_t index) {
	const auto past = blocks.lower_bound({indent, false});
	if(past != blocks.begin()) std::prev(past)->second.last = index;
}

void openIndents::join(const openIndents& other) {
	for(const auto& [start, theirs] : other.blocks) {
		block& own = blocks[start];
		own.last = std::max(own.last, theirs.last);
		own.places.insert(own.places.end(), theirs.places.begin(), theirs.places.end());
	}
}

void openIndentedBlocks::open(std::size_t place) {
	const std::string_view line = (*lines)[(*found)[place].first];
	blocks.open(place, {lineShape::indentOf(line), isListItem(line)});
}

void openIndentedBlocks::readLine(std::size_t index, bool isInText) {
	if(isInText) {
		blocks.goOn(index);
		return;
	}
	const std::string_view line = (*lines)[index];
	const char first = lineShape::firstOf(line);
	if(first == '\0') return;
	if(first == '#') {
		blocks.goOnFurtherOut(lineShape::indentOf(line), index);
		return;
	}
	while(!blocks.isEmpty() && !goesOn(blocks.innermost(), line)) blocks.closeInnermost();
	blocks.goOn(index);
}

void openIndentedBlocks::open(codeReader& reader, std::size_t place) {
	open(place);
	reader.readLine((*lines)[(*found)[place].first], [](char, std::size_t) {});
}

void openIndentedBlocks::readLine(codeReader& reader, std::size_t index) {
	readLine(index, reader.isInText());
	reader.readLine((*lines)[index], [](char, std::size_t) {});
}

void openEndedBlocks::open(std::size_t place) {
	blocks.open(place, {lineShape::indentOf((*lines)[(*found)[place].first]), false});
}

void openEndedBlocks::readLine(std::size_t index, bool isInText) {
	if(isInText) {
		blocks.goOn(index);
		return;
	}
	const std::string_view line = (*lines)[index];
	if(lineShape::isBlank(line)) return;
	const std::size_t indent = lineShape::indentOf(line);
	while(!blocks.isEmpty() && blocks.innermost().indent > indent) blocks.closeInnermost();
	if(!blocks.isEmpty() && blocks.innermost().indent == indent) {
		const bool isEnd = regex::matches(END_WORD, line);
		if(isEnd) blocks.goOn(index);
		if(isEnd || !regex::matches(MIDDLE_WORD, line)) blocks.closeInnermost();
	}
	blocks.goOnFurtherOut(indent, index);
}

void openEndedBlocks::open(codeReader& reader, std::size_t place) {
	open(place);
	reader.readLine((*lines)[(*found)[place].first], [](char, std::size_t) {});
}

void openEndedBlocks::readLine(codeReader& reader, std::size_t index) {
	readLine(index, reader.isInText());
	reader.readLine((*lines)[index], [](char, std::size_t) {});
}
