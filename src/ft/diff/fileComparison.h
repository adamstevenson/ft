#pragma once
#include "diffProgram.h"
#include "diffSide.h"
#include "text.h"

#include <string>

class fileComparison {
public:
	static constexpr long long DEFAULT_LIMIT = 200;

	// How many diff lines to show, and whether the call asked for that many: a limit asks for the text diff.
	struct view {
		long long limit = DEFAULT_LIMIT;
		bool isAsked = false;
	};

	struct lineCounts {
		long long added = 0;
		long long removed = 0;
	};

	// What diff -u says of two files.
	struct textDiff {
		Strings lines;
		long long hunks = 0;
		lineCounts changed;
	};

	// The exit code.
	static int emit(const diffSide& left, const diffSide& right, const view& view);
	static textDiff unified(const diffTarget& left, const diffTarget& right, const Strings& options = {});
	// How many lines unified() would show of each kind, for files of any size: none is held.
	static lineCounts changedLines(const std::string& left, const std::string& right);
};
