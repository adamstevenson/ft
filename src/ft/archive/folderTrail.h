#pragma once
#include <string>

// A place among the folders an archive extracts into that moves one folder at a time, so that following a link of
// thousands of steps takes the time of those steps.
class folderTrail {
public:
	virtual ~folderTrail() = default;
	virtual void enter(const std::string& folder) = 0;
	// Not from the top folder.
	virtual void leave() = 0;
	virtual bool isAtLink() const = 0;
	// From the top folder, '' for that one.
	virtual const std::string& path() const = 0;
};
