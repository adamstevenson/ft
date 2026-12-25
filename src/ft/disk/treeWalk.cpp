#include "treeWalk.h"

#include "excludeList.h"
#include "files.h"
#include "ftReport.h"
#include "shownPath.h"
#include "unreadableFolder.h"
#include "wording.h"

#include <cerrno>
#include <vector>

namespace {
	// Past this many skipped folders, the note counts them and names a few.
	constexpr std::size_t PASSED_OVER_NAMED = 2;
}

walkedEntry::walkedEntry(const std::string& path) : walkedEntry(path, 0) {}

walkedEntry::walkedEntry(const std::string& path, mode_t kindBits) : place(path) {
	known.st_mode = kindBits;
	if(kindBits == 0) status();
}

const struct stat& walkedEntry::status() const {
	if(isRead) return known;
	isRead = true;
	const std::optional<struct stat> found = files::linkStatus(place);
	isGone = !found;
	if(found) known = *found;
	return known;
}

bool walkedEntry::isThere() const {
	status();
	return !isGone;
}

void treeWalk::stayOnFilesystemOf(const std::string& folder) {
	staysOnDevice = true;
	device = walkedEntry(folder).status().st_dev;
}

void treeWalk::entries(const std::string& folder, const visitor& visit) {
	isStopped = false;
	if(excluded != nullptr) excluded->searchFrom(folder);
	// The folder's, with room made after it for each entry's name in turn.
	std::string path = text::trimRight(folder, "/");
	openFolders way;
	enter(path, way);
	while(!isStopped && way.next()) {
		const auto& [name, kindBits] = way.entry();
		path.resize(way.folder());
		path += '/';
		path += name;
		if(excluded != nullptr && excluded->excludes(path)) continue;
		const walkedEntry entry(path, kindBits);
		if(kindBits == 0 && !entry.isThere()) continue;
		if(entry.isFolder() && !isEntered(entry, name)) continue;
		visit(entry);
		if(!isStopped && entry.isFolder() && deepest != way.depth()) enter(path, way);
	}
}

void treeWalk::enter(const std::string& path, openFolders& way) {
	std::string folder = path;
	if(folder.empty()) folder = "/";
	std::optional<std::vector<files::entry>> listed = files::entries(folder);
	if(listed && unreadableFolder::canEnter(folder)) {
		way.enter(path.size(), std::move(*listed));
	} else {
		unreadableFolders.push_back(folder);
	}
}

bool treeWalk::isEntered(const walkedEntry& folder, const std::string& name) {
	if(text::isOneOf(name, skipped)) {
		passedOver.push_back(folder.path());
		return false;
	}
	if(staysOnDevice && !folder.isThere()) {
		// One deleted meanwhile holds nothing to miss.
		if(errno != ENOENT) unreadableFolders.push_back(folder.path());
		return false;
	}
	if(staysOnDevice && folder.status().st_dev != device) {
		otherFilesystems.push_back(folder.path());
		return false;
	}
	return true;
}

void treeWalk::notes(const std::string& howToInclude) const {
	for(const std::string& words : unseen(howToInclude)) ftReport::note(words);
}

std::string treeWalk::unseenWords(const std::string& howToInclude) const {
	std::string words;
	for(const std::string& part : unseen(howToInclude)) words += "; " + part;
	return words;
}

Strings treeWalk::unseen(const std::string& howToInclude) const {
	Strings parts;
	if(!passedOver.empty()) parts.push_back("skipped " + passedOverWords() + "; " + howToInclude);
	if(!otherFilesystems.empty()) {
		parts.push_back("not entered, other filesystems: " + briefList::ofPaths(otherFilesystems));
	}
	if(!unreadableFolders.empty()) parts.push_back("could not read " + unreadableFolder::listed(unreadableFolders));
	return parts;
}

// "a/.git" for one or two folders; "14 folders named .git, node_modules (a/.git, b/node_modules, ...)"
// for more, since the list of every one costs more than it tells.
std::string treeWalk::passedOverWords() const {
	if(passedOver.size() <= PASSED_OVER_NAMED) return briefList::ofPaths(passedOver);
	Strings names;
	for(const std::string& path : passedOver) {
		const std::string name = files::nameOf(path);
		if(!text::isOneOf(name, names)) names.push_back(name);
	}
	std::string examples;
	for(std::size_t index = 0; index < PASSED_OVER_NAMED; index++) examples += shownPath::of(passedOver[index]) + ", ";
	return std::to_string(passedOver.size()) + " folders named " + text::join(", ", names) + " (" + examples + "...)";
}
