#pragma once
#include <string>
#include <unordered_map>

// What git says of the paths under a folder, from one `git status`: modified, staged, untracked, ignored
// or conflicted, so a listing can say it without a second call. Outside a repository, or where git
// fails, it knows nothing and every path answers ''.
class gitStates {
public:
	static gitStates under(const std::string& folder);
	bool knows() const { return !root.empty(); }
	// The path's own state, or that of an untracked or ignored folder above it; '' for a clean tracked
	// path, and for every path outside the repository.
	std::string of(const std::string& path) const;
	// How many changed paths lie under a folder, ignored ones left out.
	long long changedInside(const std::string& folder) const;

private:
	std::string root;
	// Paths relative to the repository root, a folder git reports whole ending in /, => state word.
	std::unordered_map<std::string, std::string> states;
	// Each folder above a changed path, '' for the root => how many lie under it, ignored ones left out.
	std::unordered_map<std::string, long long> changesUnder;

	void countChanges();
	std::string relative(const std::string& path) const;
};
