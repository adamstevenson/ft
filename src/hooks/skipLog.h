#pragma once
#include <string>

// Where a gate records each time it let something through without a review. A gate that skips in silence is worse than
// one that was never installed.
class skipLog {
public:
	// A file in ~/.claude.
	explicit skipLog(const std::string& name);
	// "2026-12-24 05:10:00  <reason>  <detail>"
	void add(const std::string& reason, const std::string& detail) const;

private:
	std::string path;
};
