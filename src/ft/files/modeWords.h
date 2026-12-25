#pragma once
#include "text.h"

#include <string>
#include <sys/types.h>

// A permission mode in words, for the reader who would otherwise decode rwxr-x--- by hand, and what a
// change of mode adds and removes.
class modeWords {
public:
	// Who a mode speaks of, and how far left its three bits stand.
	struct permissionClass {
		const char* name;
		int shift;
	};
	static constexpr permissionClass CLASSES[] = {{"owner", 6}, {"group", 3}, {"others", 0}};

	// Whether the mode lets this class read.
	static bool letsRead(mode_t mode, const permissionClass& who) { return ((mode >> who.shift) & 4) != 0; }
	// "owner read/write, group read, others nothing"
	static std::string of(mode_t mode);
	// "adds execute for owner, group and others; removes write for group"
	static std::string change(mode_t before, mode_t after);
};
