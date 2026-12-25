#pragma once
#include "textEdit.h"

#include <string>
#include <string_view>
#include <vector>

// A stretch of a text, which later edits of the text move.
struct editPlace {
	std::size_t start;
	std::size_t end;

	// Where the replacement of each of these edits is once all are made; they are in the order of their places.
	static std::vector<editPlace> of(const std::vector<textEdit>& edits);

	void moveAlong(const std::vector<textEdit>& edits);
	bool overlaps(const editPlace& other) const { return start < other.end && other.start < end; }
	// "L12", or "L12-15" for a text of several lines, the blank ones around it left out.
	std::string linesIn(std::string_view text) const;
};
