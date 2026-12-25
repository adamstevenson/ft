#pragma once
#include <string>
#include <sys/stat.h>

// The copy of a file with holes, stretches never written that take no space: they stay holes, as cp leaves them.
class sparseCopy {
public:
	// Whether the file takes less room on the disk than its size, so that it may have holes.
	static bool applies(const struct stat& status);
	// Writes over what the target holds. False when it failed, the reason in files::lastProblem().
	static bool make(const std::string& from, const std::string& to);
};
