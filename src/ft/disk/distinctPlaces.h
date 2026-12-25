#pragma once
#include "text.h"

#include <string>
#include <unordered_map>
#include <unordered_set>

// The places paths name, however each is spelled: "./a/x", met in ".", is "a/x", met in "a". A symlink is a place of
// its own. Each folder is resolved once, so asking for every file of a walk stays cheap.
class distinctPlaces {
public:
	// Whether a path is given twice or lies under another, so that walks of them could meet a file twice.
	static bool overlap(const Strings& paths);
	// The path with its folder resolved and its own name kept.
	std::string of(const std::string& path) const;
	// Where the path leads: of a symlink, the place of its target. One that leads nowhere is its own place.
	std::string reached(const std::string& path) const;
	// Whether the place is met for the first time.
	bool add(const std::string& path) { return met.insert(of(path)).second; }

private:
	// Each folder as spelled => where it is, without a slash at the end.
	mutable std::unordered_map<std::string, std::string> folders;
	std::unordered_set<std::string> met;
};
