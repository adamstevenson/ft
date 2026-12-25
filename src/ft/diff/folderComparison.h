#pragma once
#include <string>

// Two folders compared entry by entry, symlinks never followed: what only one side has, what differs and by how
// much, a mode, a link target or a type (file, symlink, folder) that changed, and how many files are the same. .git
// is left out on both sides, and said to be.
class folderComparison {
public:
	// The exit code.
	static int emit(const std::string& left, const std::string& right);
};
