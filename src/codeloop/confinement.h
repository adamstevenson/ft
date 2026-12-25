#pragma once
#include "loopCall.h"

#include <functional>

// How the project's tests are run: as the call says, in the same sandbox as the tools or with the user's rights, and
// without the keys of Claude Code.
namespace confinement {
	// Does the work so and returns the exit code it returned. Without a sandbox that is in this process.
	int run(const loopCall& call, const std::function<int()>& work);
}
