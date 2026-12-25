#pragma once
#include "batchScope.h"
#include "text.h"

#include <optional>
#include <string>
#include <vector>

// Whole lines of a file, 1-based, the last one included.
struct lineAddress {
	long long start;
	long long end;
};

// One section of a batch: its command and the text under it.
struct batchSegment {
	// replace, with or delete; closing for the boundary alone, which ends the batch.
	std::string directive;
	// The file name or glob the command is kept to, '' for every file.
	std::string filter;
	// The line the anchor is near.
	std::optional<long long> hint = std::nullopt;
	bool isRegex = false;
	// Of the pattern, or of the anchor as it stands.
	bool takesEveryMatch = false;
	std::optional<lineAddress> address = std::nullopt;
	std::string text = "";
};

// The batch on stdin. Its first line declares the boundary and gives the first command, and
// every boundary line after it gives the next, so replaces and deletes share one atomic call.
class batchSegments {
public:
	static std::vector<batchSegment> read();
	// The segments whose commands apply to this file of the batch, each replace with its 'with'.
	static std::vector<batchSegment> forFile(const std::vector<batchSegment>& segments, const std::string& path,
		const batchScope& scope);
	// A filter that matches no file is refused: a typo must not leave work out unseen.
	static void requireFiltersUsed(const std::vector<batchSegment>& segments, const batchScope& scope);
};
