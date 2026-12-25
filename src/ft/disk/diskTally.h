#pragma once
#include "distinctFiles.h"
#include "orderedMap.h"
#include "specialFiles.h"
#include "text.h"
#include "timeBound.h"
#include "treeWalk.h"

#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

// The space some files take: their apparent sizes and the blocks allocated to them, each summed.
struct spaceTally {
	long long bytes = 0;
	long long disk = 0;
	long long files = 0;

	void add(const spaceTally& more);
};

// What du ranks by: &spaceTally::bytes, the apparent size, or &spaceTally::disk.
using spaceMeasure = long long spaceTally::*;

struct spaceEntry {
	std::string path;
	spaceTally space;
	bool isFolder = false;
	// Names in it of hard-linked files that were counted already.
	long long countedElsewhere = 0;
};

// What ft du counts as it walks: every file once (a hard-linked file is one file), the files changed
// since a moment (every file without one), how those split over the ranked entries, and the largest of them.
class diskTally {
public:
	diskTally(const std::optional<timeBound>& since, std::size_t keep) : since(since), keep(keep) {}

	const std::optional<timeBound> since;
	// How many entries and files the report lists.
	const std::size_t keep;

	// One path measured lies in another: each has all it holds in its row, and the totals count it once.
	void allowOverlap() { hasOverlap = true; }
	bool allowsOverlap() const { return hasOverlap; }
	// The entries are the paths a call gave, and a folder among them that adds nothing is one of the answers too.
	void rankGivenPaths() { ranksGivenPaths = true; }

	void addEntry(const std::string& path, bool isFolder);
	// One entry of a walk, counted for the ranked entry it lies in. A link is never followed and its bytes
	// never counted: what it leads to is counted where it lives, or is not under the folder at all.
	void add(const std::string& entry, const walkedEntry& met) { add(entry, met.path(), met.status()); }
	void add(const std::string& entry, const std::string& path, const struct stat& status);
	// A path given as a link, measured at the place it leads to.
	void addFollowedRoot(const std::string& link, const std::string& target) { followed[link] = target; }

	long long folders() const { return folderCount; }
	const Strings& links() const { return linkPaths; }
	const orderedMap<std::string, std::string>& followedRoots() const { return followed; }
	// Every name of a file met, for the count of regular files and the names they go by.
	const distinctFiles& names() const { return fileNames; }
	const specialFiles& specials() const { return pipesAndSuch; }
	const spaceTally& total() const { return everyFile; }
	// The files changed since the moment.
	const spaceTally& counted() const { return changedFiles; }

	// The entries holding counted files, largest first, and after them the given paths that add nothing. Empty when
	// nothing is counted at all.
	std::vector<spaceEntry> entriesBy(spaceMeasure measure) const;
	std::vector<spaceEntry> largestFilesBy(spaceMeasure measure) const;

private:
	long long folderCount = 0;
	Strings linkPaths;
	orderedMap<std::string, std::string> followed;
	distinctFiles fileNames;
	specialFiles pipesAndSuch;
	bool hasOverlap = false;
	bool ranksGivenPaths = false;
	// The hard-linked files met, or with an overlap everything met.
	std::set<std::pair<dev_t, ino_t>> seen;
	std::set<std::pair<dev_t, ino_t>> seenInRow;
	spaceTally everyFile;
	spaceTally changedFiles;
	orderedMap<std::string, spaceEntry> entries;
	std::vector<spaceEntry> largest;

	void addToTotals(const std::string& path, const struct stat& status);
	bool addsToRow(const struct stat& status, bool isRepeat);
	bool isCounted(const struct stat& status) const { return !since || since->isBefore(status); }
	void addName(const struct stat& status);
	bool isRanked(const spaceEntry& entry) const;
	void trimLargest();
};
