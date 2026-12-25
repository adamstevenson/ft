#pragma once
#include <string>

// What becomes of a file that is at a destination by the time it is written.
enum class standingFile { replaced, refused };

// A rename that replaces nothing. What was free when a command looked can be taken by the time it writes.
// These answer false when something is there (errno is EEXIST) or the system refuses, with the reason in
// files::lastProblem().
namespace freePlace {
	bool take(const std::string& from, const std::string& to);
	// The same for a filesystem that cannot look and rename in one step: through a second name of the file, which the
	// system never puts over another. A folder, or a file that takes no second name, is renamed right after a look.
	bool takeInSteps(const std::string& from, const std::string& to);
}
