#pragma once

// The line an anchor is near: as the caller counts them, in the file, and where that is in the text by now.
struct lineHint {
	// How many lines a hint may be off.
	static constexpr long long SLOP = 3;

	long long given;
	long long line;
};
