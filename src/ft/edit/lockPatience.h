#pragma once

// How long a command waits for the locks that other programs hold on its files, all of them together: some programs
// keep a lock for as long as they run, and each file of a large edit would wait anew.
class lockPatience {
public:
	// Waits a moment before the next try; false, at once, when the command has waited as long as it may.
	static bool waits(double seconds);
};
