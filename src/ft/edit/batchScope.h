#pragma once
#include "text.h"

#include <map>
#include <set>
#include <string>

// The files of a batch, and which of them a command is for that is kept to some: "replace in *.php".
class batchScope {
public:
	// The files as the batch names them, each once.
	explicit batchScope(const Strings& paths);

	// Whether a command with this filter is for this file of the batch. '' is for every file, and a filter that is the
	// path of one of them, a link or what it leads to, for that one alone.
	bool takes(const std::string& filter, const std::string& path) const;
	bool takesAny(const std::string& filter) const;

private:
	// Each file as given => as it is once links are followed.
	std::map<std::string, std::string> files;
	std::set<std::string> names;
};
