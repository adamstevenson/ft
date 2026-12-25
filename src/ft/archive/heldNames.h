#pragma once
#include "archiveReader.h"

#include <set>
#include <string>

// Every name the entries of an archive hold, the folders above each included, since a zip may list a file without its
// folder. Those folders are found in the names below them: kept as names of their own, they would take memory with the
// square of a path's length.
class heldNames {
public:
	void add(const archiveEntry& entry);
	bool contains(const std::string& name) const;

private:
	// Of the entries themselves, without a / at the start.
	std::set<std::string> names;
};
