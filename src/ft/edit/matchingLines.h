#pragma once
#include "batchSegments.h"
#include "lineHint.h"
#include "textEdit.h"

#include <optional>
#include <string>
#include <vector>

// The lines a batch command picks by a pattern. The replacement takes the place of the whole line, so one that would
// lose what stands beside the match is refused: it was written for the match alone. Measured: Haiku 4.5 sent /300/ with
// 350, which left "350" of a line of prices, and the answer was a success.
class matchingLines {
public:
	// The edits, in the order of their places. The hint names one line among several.
	static std::vector<textEdit> editsOf(const std::string& content, const batchSegment& segment,
		const std::string& replacement, const std::optional<lineHint>& hint);
};
