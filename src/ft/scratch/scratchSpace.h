#pragma once
#include "orderedMap.h"
#include "text.h"

#include <string>

// Scratch files and folders for one job: under $CLAUDE_JOB_DIR/tmp when the harness sets it, so jobs running side by
// side never share a name, else under the system temp dir per user. A manifest beside them lists what ft tmp made and
// which session made it, so clean removes exactly the caller's own and nothing else: sessions without a job dir share
// one folder.
class scratchSpace {
public:
	struct cleaning {
		Strings removed;
		// How many had already gone.
		long long gone = 0;
		// "path: reason" for each that could not be removed, and stays listed.
		Strings failed;
		// The paths other sessions made, kept.
		Strings others;
	};

	static scratchSpace forThisJob();

	const std::string& root() const { return folder; }
	// Each makes one, its name ending in ending, and gives its path.
	std::string makeFile(const std::string& ending) const;
	std::string makeFolder(const std::string& ending) const;
	// What ft tmp made here that is still there: path => whether this session made it.
	orderedMap<std::string, bool> madePaths() const;
	// Removes what this session's ft tmp calls made.
	cleaning clean() const;
	// Entries here other than the manifest.
	long long entryCount() const;

private:
	std::string folder;

	explicit scratchSpace(const std::string& folder) : folder(folder) {}
	std::string freshPath(const std::string& ending) const;
	void prepareRoot() const;
	std::string manifestPath() const;
	// Whether the path is directly in the folder, however the call that made it spelled the job folder.
	bool owns(const std::string& path) const;
};
