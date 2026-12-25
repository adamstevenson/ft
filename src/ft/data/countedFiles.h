#pragma once
#include "caseMisses.h"
#include "text.h"

#include <string>

// The files that the paths of a tally or stats call name, each once however many of the paths lead to it: a folder
// stands for the text files in it and in every folder below, and a glob for the files it matches.
class countedFiles {
public:
	explicit countedFiles(const Strings& given);

	const Strings& paths() const { return found; }
	// The files the globs passed over only for their letter case.
	const caseMisses& misses() const { return globCaseMisses; }

private:
	Strings found;
	caseMisses globCaseMisses;

	void addAllFrom(const std::string& path);
	void addTextFilesBelow(const std::string& folder);
	void dropRepeats();
};
