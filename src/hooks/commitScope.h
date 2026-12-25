#pragma once
#include "text.h"

// What a git commit will carry, read off its arguments as git reads them. A plain commit takes the index. A pathspec
// and -a take the files as they are on disk. --include takes both, and an option not known here could do anything, a
// long one cut short included: those are reviewed as the whole working tree, which is more than they carry and never
// less.
struct commitScope {
	// As git reads them in the folder it runs in. ":/" is the whole tree from any folder of it, which a commit without
	// paths carries.
	Strings paths = {":/"};
	bool isStagedOnly = false;

	// Of the arguments that begin with commit.
	static commitScope of(const Strings& arguments);
};
