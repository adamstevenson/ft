#pragma once
#include <string>

// The letters git writes for a change (git status, git diff --name-status), in words.
class gitChange {
public:
	// "modified", "added", "deleted", "renamed", "copied" or "type changed"; '' for any other letter.
	static std::string word(char letter);
	// "both modified", "deleted by them": what the two letters of an unmerged path say; '' for any others.
	static std::string conflict(const std::string& letters);
};
