#pragma once
#include "alikeReadings.h"
#include "codeReader.h"
#include "lineBlock.h"

#include <list>
#include <vector>

// Reads the blocks that open at several lines of a text in one pass. Each is read as though the text began with its
// line, so that a quote left open above it does no harm: it starts with a reader of its own, and readers that have
// come to stand alike go on as one.
//
// found holds a block for each line, in order, whose first line is set. openBlocks are those one reader has open:
//   open(reader, place)       takes up the block at a place of found, its first line still to be read
//   readLine(reader, index)   reads the next line and ends the blocks that end with it, in found
//   isAlike(other), join(other), isEmpty()
//   endText()                 ends what is open where the text ends
template<typename openBlocks>
class sharedReading {
public:
	static void run(const codeLexis& lexis, const std::vector<lineBlock>& found, std::size_t lineCount,
		const openBlocks& none) {
		std::list<reading> readings;
		const std::size_t blockCount = found.size();
		std::size_t begun = 0;
		std::size_t index = 0;
		while(index < lineCount && (begun < blockCount || !readings.empty())) {
			if(readings.empty()) index = found[begun].first;
			for(reading& each : readings) each.blocks.readLine(each.reader, index);
			if(begun < blockCount && found[begun].first == index) {
				reading& started = readings.emplace_back(reading{codeReader(lexis), none});
				started.blocks.open(started.reader, begun);
				begun++;
			}
			alikeReadings::join(readings);
			readings.remove_if([](const reading& each) { return each.blocks.isEmpty(); });
			index++;
		}
		for(reading& each : readings) each.blocks.endText();
	}

private:
	struct reading {
		codeReader reader;
		openBlocks blocks;

		bool isAlike(const reading& other) const {
			return reader.isAlike(other.reader) && blocks.isAlike(other.blocks);
		}
		void join(reading&& other) { blocks.join(other.blocks); }
	};
};
