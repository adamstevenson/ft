#include "crowdedFolders.h"

#include "files.h"
#include "ftReport.h"
#include "givenPath.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr std::size_t MOST_ROWS = 50;
}

crowdedFolders::crowdedFolders(const std::vector<entry>& entries, const Strings& named) {
	if(entries.size() <= MOST_ROWS) return;
	orderedMap<std::string, folderTally> counted;
	for(const entry& listed : entries) {
		folderTally& tally = counted[files::folderOf(listed.path)];
		tally.entries++;
		tally.holdsOnlyFiles = tally.holdsOnlyFiles && listed.isFile;
		tally.bytes += listed.bytes;
		tally.largest = std::max(tally.largest, listed.bytes);
		tally.newest = std::max(tally.newest, listed.modified);
	}
	Strings walkedFrom;
	for(const std::string& folder : named) walkedFrom.push_back(givenPath::tidy(folder));
	for(const auto& [folder, tally] : counted) {
		const bool isFolded = tally.entries > MOST_ROWS && tally.entries < entries.size();
		if(isFolded && !text::isOneOf(folder, walkedFrom)) tallies[folder] = tally;
	}
}

std::string crowdedFolders::folderTally::counted() const {
	if(holdsOnlyFiles) return quantity::of(entries, "file", "files");
	return quantity::of(entries, "entry", "entries");
}

std::string crowdedFolders::holding(const std::string& path) const {
	if(tallies.empty()) return "";
	const std::string folder = files::folderOf(path);
	if(tallies.has(folder)) return folder;
	return "";
}

bool crowdedFolders::isCrowded(const std::string& folder) const {
	return tallies.has(givenPath::tidy(folder));
}

crowdedFolders::folderTally crowdedFolders::tally(const std::string& folder) const {
	return tallies.get(givenPath::tidy(folder));
}

void crowdedFolders::writeNote() const {
	orderedMap<std::string, Strings> byParent;
	for(const auto& [folder, tally] : tallies) byParent[files::folderOf(folder)].push_back(folder);
	for(const auto& [parent, folders] : byParent) {
		const std::string advice = "; paths=[\"" + shownPath::whole(folders[0]) + "\"] lists ";
		Strings described;
		for(const std::string& folder : folders) {
			std::string name = shownPath::onOneLine(files::nameOf(folder));
			if(folders.size() == 1) name = shownPath::of(folder);
			const folderTally tally = tallies.get(folder);
			described.push_back(name + "/ (" + tally.counted() + ", largest "
				+ byteSize::exactWithin(tally.largest) + ")");
		}
		if(folders.size() == 1) {
			ftReport::note(described[0] + " is one row" + advice + "it");
		} else {
			ftReport::note("in " + shownPath::marked(parent) + ", one row each: " + briefList::of(described)
				+ advice + "one");
		}
	}
}
