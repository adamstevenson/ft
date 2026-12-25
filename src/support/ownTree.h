#pragma once
#include <string>

// A folder that this program made for the temporary files of others.
namespace ownTree {
	// Removes it whole. Folders in it that the user himself may not change, as some package managers leave them, are
	// opened first. False when something is still there, the reason in files::lastProblem().
	bool remove(const std::string& folder);
}
