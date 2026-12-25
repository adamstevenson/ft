#pragma once
#include <string>

// The POSIX access control list of a file, and of a folder the default one for what is made in it as well. With a list
// the group bits of the mode are its mask, not what the group may do: the mode without the list lets in others. Each
// answers whether it succeeded, the reason in files::lastProblem().
namespace accessList {
	// The list of one on the other, or none where it has none: what is made in a folder with a default list has one.
	bool copy(const std::string& from, const std::string& to);
	// The same, but the other keeps what its folder gave it where the one has none.
	bool copyWhereGiven(const std::string& from, const std::string& to);
}
