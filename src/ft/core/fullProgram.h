#pragma once

// libcurl and libzip take longer to load than ft takes to run, so only ft-full, the same program built
// with them, links them. What needs them is in src/full; ft has it as a call of require().
namespace fullProgram {
	// In ft: this process becomes ft-full, which runs the same call from its start. Call it before anything is
	// written or read from stdin. In ft-full: nothing.
	void require();
}
