#pragma once
#include "text.h"

// The names of the folders a search or a walk does not enter.
namespace skippedFolders {
	// Version control, and Claude's own per-project state (worktrees under .claude are whole second copies of the repo).
	inline const Strings STATE = {".git", ".claude"};
	// Those and the code of others, for a look at a project's own code.
	inline const Strings NOT_OWN_CODE = {".git", ".claude", "vendor", "node_modules"};
	// Vendored code and tool state: big, rarely what a look through a tree's files is about.
	inline const Strings BULKY = {".git", "node_modules", "vendor"};
}
