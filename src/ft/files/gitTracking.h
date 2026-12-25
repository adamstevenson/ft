#pragma once
#include "text.h"

// The paths git tracks, asked of git itself without a shell. A path outside a repository, or any path without git
// installed, is not tracked.
class gitTracking {
public:
	// Those of the paths that are tracked, in the order given.
	static Strings trackedOf(const Strings& paths);
};
