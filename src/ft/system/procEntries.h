#pragma once
#include <string>

// /proc/<pid>/environ and /proc/<pid>/cmdline hold NUL-separated entries, not binary data: show reads them
// one entry per line, an environment's values masked as ft env masks them.
class procEntries {
public:
	static bool applies(const std::string& path);
	// Notes how it was read.
	static std::string text(const std::string& path);
};
