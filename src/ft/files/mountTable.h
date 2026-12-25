#pragma once
#include <string>
#include <vector>

// The mounted filesystems from /proc/mounts: what df lists and stat names as a path's mount. The
// kernel's pseudo filesystems, and whatever a container mounts over /proc and /sys, hold no files
// anyone stores, so listing them only hides the real ones.
class mountTable {
public:
	struct mount {
		std::string device = "?";
		std::string point = "/";
		std::string type = "?";
	};

	// Every mount in mount order.
	static std::vector<mount> all();
	static std::vector<mount> real();
	// The mount a path lives on: the deepest mount point above it, the later one when two share a point.
	static mount holding(const std::string& path);
};
