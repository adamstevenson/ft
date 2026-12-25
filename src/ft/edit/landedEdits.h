#pragma once
#include "batchSegments.h"
#include "editPlace.h"

#include <string>
#include <vector>

// Where the edits of a batch ended up whose anchors stand in several places: those pinned by a line, and those made at
// every match. Measured: 9 of 10 runs on files of like lines read them again after the write, as nothing told them.
class landedEdits {
public:
	// The edits one command makes, before they are made.
	void add(const batchSegment& segment, const std::vector<textEdit>& edits);
	// "L30-33, L50; cut above L57", in the lines of the finished text and their order; '' when no edit was pinned.
	std::string words(const std::string& updated) const;

private:
	struct landing {
		editPlace place;
		bool isCut;
	};

	std::vector<landing> landings;
	std::size_t unlisted = 0;
};
