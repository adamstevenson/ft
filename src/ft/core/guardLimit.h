#pragma once

// The largest file that is read once more to guard an edit or a search, or to add a hint to its answer.
class guardLimit {
public:
	// Past this many bytes the extra pass costs more than what it guards is worth.
	static constexpr long long LARGEST_FILE = 16777216;
};
