#pragma once
#include "text.h"

#include <string>

// What a successful git call's raw output leaves unsaid, each a note under it: the staged paths of a short status, what
// a branch list or --all covers against HEAD's history, and which line of git show belongs to which commit.
class gitNotes {
public:
	static Strings on(const Strings& command, const std::string& output, const std::string& folder);
};
