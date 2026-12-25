#include "diskTally.h"

#include "allocatedSize.h"

#include <algorithm>
#include <unordered_set>

namespace {
	// The largest-files list is cut back to the kept rows once it grows this many times past them.
	constexpr std::size_t TRIM_AT = 4;

	void rank(std::vector<spaceEntry>& listed, spaceMeasure measure) {
		std::stable_sort(listed.begin(), listed.end(), [measure](const spaceEntry& left, const spaceEntry& right) {
			return left.space.*measure > right.space.*measure;
		});
	}

	bool isCountedKind(const struct stat& status) {
		return !S_ISDIR(status.st_mode) && !S_ISLNK(status.st_mode);
	}

	spaceTally spaceOf(const struct stat& status) {
		return {static_cast<long long>(status.st_size), allocatedSize::of(status), 1};
	}
}

void spaceTally::add(const spaceTally& more) {
	bytes += more.bytes;
	disk += more.disk;
	files += more.files;
}

void diskTally::addEntry(const std::string& path, bool isFolder) {
	entries[path] = {path, {}, isFolder, 0};
	seenInRow.clear();
}

void diskTally::add(const std::string& entry, const std::string& path, const struct stat& status) {
	const bool isFile = isCountedKind(status);
	const bool canRepeat = hasOverlap || (isFile && status.st_nlink > 1);
	const bool isRepeat = canRepeat && !seen.emplace(status.st_dev, status.st_ino).second;
	if(isFile && !(isRepeat && hasOverlap)) addName(status);
	if(!isRepeat) addToTotals(path, status);
	if(!isFile || !isCounted(status)) return;
	if(addsToRow(status, isRepeat)) {
		entries[entry].space.add(spaceOf(status));
	} else {
		entries[entry].countedElsewhere++;
	}
}

void diskTally::addName(const struct stat& status) {
	if(S_ISREG(status.st_mode)) {
		fileNames.add(status);
	} else {
		pipesAndSuch.add(status);
	}
}

bool diskTally::addsToRow(const struct stat& status, bool isRepeat) {
	if(!hasOverlap) return !isRepeat;
	return seenInRow.emplace(status.st_dev, status.st_ino).second;
}

void diskTally::addToTotals(const std::string& path, const struct stat& status) {
	if(S_ISDIR(status.st_mode)) folderCount++;
	if(S_ISLNK(status.st_mode)) linkPaths.push_back(path);
	if(!isCountedKind(status)) return;
	const spaceTally space = spaceOf(status);
	everyFile.add(space);
	if(!isCounted(status)) return;
	changedFiles.add(space);
	largest.push_back({path, space, false});
	if(largest.size() > TRIM_AT * keep) trimLargest();
}

// The largest files by either measure are kept, so a ranking by disk finds the same files.
void diskTally::trimLargest() {
	std::vector<spaceEntry> kept = largestFilesBy(&spaceTally::bytes);
	std::unordered_set<std::string> met;
	for(const spaceEntry& file : kept) met.insert(file.path);
	for(const spaceEntry& file : largestFilesBy(&spaceTally::disk)) {
		if(met.insert(file.path).second) kept.push_back(file);
	}
	largest = std::move(kept);
}

std::vector<spaceEntry> diskTally::entriesBy(spaceMeasure measure) const {
	std::vector<spaceEntry> ranked;
	if(changedFiles.files == 0) return ranked;
	for(const auto& [path, entry] : entries) {
		if(isRanked(entry)) ranked.push_back(entry);
	}
	rank(ranked, measure);
	return ranked;
}

// A file given that a filter turns away is no answer, and a link given that leads nowhere has a note.
bool diskTally::isRanked(const spaceEntry& entry) const {
	if(entry.space.files > 0) return true;
	return ranksGivenPaths && (entry.isFolder || entry.countedElsewhere > 0);
}

std::vector<spaceEntry> diskTally::largestFilesBy(spaceMeasure measure) const {
	std::vector<spaceEntry> ranked = largest;
	rank(ranked, measure);
	if(ranked.size() > keep) ranked.resize(keep);
	return ranked;
}
