#pragma once
#include <string>

// ft archive extract. Every entry is checked before anything is written: one that would land outside the target
// folder (an absolute name, a .. segment, a path through a link the archive makes or one already there), a path through
// a file the archive makes, or a link leading outside it or through another link refuses the whole extraction, as does
// an existing file unless forced.
class archiveExtraction {
public:
	// The exit code.
	static int run(const std::string& archive, const std::string& to, bool isForced, long long limit);
};
