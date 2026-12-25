#pragma once
#include "orderedMap.h"
#include "text.h"

#include <string>

// The folders that hold so many of a listing's entries that a row for each would bury the rest, as a
// folder of thumbnails or cache files does: a lister shows such a folder as one row (its files, bytes
// and newest time) and notes how to list it. A folder the call named is the listing itself, and one
// holding every entry would leave nothing else to see, so neither is ever folded.
class crowdedFolders {
public:
	struct entry {
		std::string path;
		long long bytes = 0;
		long long modified = 0;
		// Neither a folder nor a link.
		bool isFile = true;
	};

	struct folderTally {
		std::size_t entries = 0;
		bool holdsOnlyFiles = true;
		long long bytes = 0;
		// The bytes of its biggest file.
		long long largest = 0;
		// Its latest modified time.
		long long newest = 0;

		// "400 files", or "400 entries" when folders or links are among them.
		std::string counted() const;
	};

	// Every entry listed, each path once, and the folders walked from.
	crowdedFolders(const std::vector<entry>& entries, const Strings& named);

	// The crowded folder a path sits directly in, or ''.
	std::string holding(const std::string& path) const;
	bool isCrowded(const std::string& folder) const;
	folderTally tally(const std::string& folder) const;
	// 'thumbs/ (400 files, largest 150 bytes) is one row; paths=["thumbs"] lists it', the folded folders of
	// one parent in one note: the largest says whether a big file hides in it.
	void writeNote() const;

private:
	orderedMap<std::string, folderTally> tallies;
};
