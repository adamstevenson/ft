#pragma once
#include "text.h"

#include <string>

// The part of a project a search took in, for a look at what lies around it.
struct searchedArea {
	// The folders searched whole.
	Strings wholeFolders;
	// The ** globs, and the folder each was searched from.
	Strings globs;
	Strings globFolders;
	// Every path named or reached by a glob, those exclude then turned away among them.
	Strings settled;

	// Keeps a glob that searches a tree: web/src/**/*.ts. One of a single folder, or from a folder that is itself a
	// pattern, says nothing of what lies around.
	void addGlob(const std::string& glob);

	bool isEmpty() const { return wholeFolders.empty() && globs.empty(); }
	Strings folders() const;
	// The whole folders and the globs, as the call gave them.
	Strings asGiven() const;
	// The settled paths with their folders resolved.
	Strings realSettled() const;
	// The globs for the names the search asked for: its include globs, else, when nothing was searched whole, the last
	// names of its ** globs.
	Strings namesAsked(const Strings& includes) const;
};
