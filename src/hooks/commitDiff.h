#pragma once
#include "codeReview.h"
#include "commitScope.h"

#include <optional>
#include <string>
#include <vector>

// The code a commit would change, as the reviewer reads it. A small file goes in whole with its changes inline, so that
// what they rely on is in view; a large one as each change with its enclosing function.
class commitDiff {
public:
	// The folder is the one the commit runs in, anywhere in its repository.
	commitDiff(std::string folder, commitScope scope) : folder(std::move(folder)), scope(std::move(scope)) {}

	// Whether these paths could cover code at all. Only a file that is there and is none is ruled out: a pattern, a folder
	// or a path that was deleted is for git to say.
	bool mayHoldCode() const;
	// Each file of code by its absolute path. Nothing when git failed, which is not the same as nothing changed.
	std::optional<std::vector<codeReview::chunk>> chunks() const;

private:
	std::string folder;
	commitScope scope;
};
