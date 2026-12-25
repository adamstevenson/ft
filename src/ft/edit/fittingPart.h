#pragma once
#include <optional>
#include <string>
#include <string_view>

// The part of a line that an anchor was copied from, when the anchor is short beside the line: compared with the whole
// line it is like none. Measured: Haiku 5.5 sent an anchor from the middle of a long line nine times, its backslashes
// doubled, and was told only that it was not found.
struct fittingPart {
	long long line;
	std::string text;

	// The first part that is the anchor line but for backslashes, Unicode spaces and signs that are not seen.
	static std::optional<fittingPart> sameButForSigns(std::string_view content, std::string_view anchorLine);
	// The part most like the anchor line among those that hold its first or second half; nothing when none is close.
	static std::optional<fittingPart> closest(std::string_view content, std::string_view anchorLine);
};
