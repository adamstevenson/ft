#pragma once
#include "codeReader.h"
#include "lineBlock.h"

#include <map>
#include <utility>
#include <vector>

// The blocks open at a line of a text that shows them by indentation. Each line that goes on with a block goes on with
// those around it too, so a line is noted for the innermost alone and handed on once that closes.
class openIndents {
public:
	// Of two blocks indented alike, a list's item is the inner one: YAML lets a list stand at its key's indentation.
	struct edge {
		std::size_t indent;
		bool isItem;

		auto operator<=>(const edge&) const = default;
	};

	// found holds the blocks, whose last line is set as each closes.
	explicit openIndents(std::vector<lineBlock>& found) : found(&found) {}

	void open(std::size_t place, edge start);
	bool isEmpty() const { return blocks.empty(); }
	edge innermost() const { return blocks.rbegin()->first; }
	void closeInnermost();
	void closeAll();
	// The line goes on with every block, or with those whose edge lies further out than an indentation.
	void goOn(std::size_t index);
	void goOnFurtherOut(std::size_t indent, std::size_t index);
	void join(const openIndents& other);

private:
	struct block {
		std::size_t last = 0;
		std::vector<std::size_t> places;
	};

	std::vector<lineBlock>* found;
	std::map<edge, block> blocks;
};

// Blocks of lines indented deeper than the line that opens them.
class openIndentedBlocks {
public:
	openIndentedBlocks(const lineViews& lines, std::vector<lineBlock>& found)
		: lines(&lines), found(&found), blocks(found) {}

	void open(std::size_t place);
	void readLine(std::size_t index, bool isInText);
	bool isEmpty() const { return blocks.isEmpty(); }
	void endText() { blocks.closeAll(); }

	// The same for sharedReading.
	void open(codeReader& reader, std::size_t place);
	void readLine(codeReader& reader, std::size_t index);
	static bool isAlike(const openIndentedBlocks&) { return true; }
	void join(const openIndentedBlocks& other) { blocks.join(other.blocks); }

private:
	const lineViews* lines;
	std::vector<lineBlock>* found;
	openIndents blocks;
};

// Blocks closed by the word end, at the indentation of the line that opens them.
class openEndedBlocks {
public:
	openEndedBlocks(const lineViews& lines, std::vector<lineBlock>& found)
		: lines(&lines), found(&found), blocks(found) {}

	void open(std::size_t place);
	void readLine(std::size_t index, bool isInText);
	bool isEmpty() const { return blocks.isEmpty(); }
	void endText() { blocks.closeAll(); }

	// The same for sharedReading.
	void open(codeReader& reader, std::size_t place);
	void readLine(codeReader& reader, std::size_t index);
	static bool isAlike(const openEndedBlocks&) { return true; }
	void join(const openEndedBlocks& other) { blocks.join(other.blocks); }

private:
	const lineViews* lines;
	std::vector<lineBlock>* found;
	openIndents blocks;
};
