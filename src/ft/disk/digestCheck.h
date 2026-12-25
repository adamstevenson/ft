#pragma once
#include "hashInputs.h"

#include <string>
#include <vector>

// ft hash --check given a digest in place of a manifest: whether a text or some files have it.
class digestCheck {
public:
	// The algorithm that gives a digest of this length: "sha256" for 64 hex digits; '' for a text that is no digest.
	static std::string algorithmOf(const std::string& digest);
	// The exit code of each, the digest's own algorithm used.
	static int ofText(const std::string& digest, const std::string& text);
	static int ofFiles(const std::string& digest, const std::vector<hashInput>& files);
};
