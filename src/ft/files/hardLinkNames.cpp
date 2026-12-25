#include "hardLinkNames.h"

#include "callerFolder.h"
#include "files.h"
#include "fileTree.h"
#include "numbers.h"
#include "pathKind.h"
#include "shownPath.h"
#include "text.h"
#include "treeWalk.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr long long MOST_ENTRIES = 50000;

	// A broken link has names of its own.
	std::string realPath(const std::string& path) {
		return files::resolved(path).value_or(fileTree::located(path));
	}

	// The caller's folder when the file is under it, else the file's own folder.
	std::string searchRoot(const std::string& real) {
		const std::string caller = files::resolved(callerFolder::path()).value_or("");
		if(files::isInside(real, caller)) return caller;
		return files::folderOf(real);
	}

	std::string whereLooked(long long seen, const std::string& root) {
		if(seen > MOST_ENTRIES) return "in the first " + numbers::grouped(MOST_ENTRIES) + " entries under " + root;
		return "under " + root;
	}

	// The path, unless it is a symlink and the status that of the file it leads to: a symlink is no name of the file.
	std::string ownName(const std::string& path, const struct stat& status) {
		if(files::isLink(path) && !pathKind::isLink(status)) return realPath(path);
		return path;
	}

	// "here/x, here/y, sib/z: all 3 names, this one included, sorted". Measured: given only the other names,
	// runs asked for every name dropped one of them when they put the list together themselves.
	std::string everyName(const std::string& own, Strings names) {
		names.push_back(shownPath::of(own));
		std::sort(names.begin(), names.end());
		return briefList::of(names) + ": all " + std::to_string(names.size()) + " names, this one included, sorted";
	}
}

hardLinkNames::hardLinkNames(const Strings& paths) {
	for(const std::string& path : paths) {
		std::optional<struct stat> status = files::status(path);
		if(!status) status = files::linkStatus(path);
		if(!status || status->st_nlink < 2 || pathKind::isFolder(*status)) continue;
		searches[searchRoot(realPath(path))].names[{status->st_dev, status->st_ino}];
	}
	for(auto& [root, wanted] : searches) walk(root, wanted);
}

void hardLinkNames::walk(const std::string& root, search& wanted) {
	treeWalk walk({});
	walk.stayOnFilesystemOf(root);
	long long seen = 0;
	walk.entries(root, [&](const walkedEntry& entry) {
		seen++;
		if(seen > MOST_ENTRIES) {
			walk.stop();
			return;
		}
		if(entry.isFolder()) return;
		const auto asked = wanted.names.find({entry.status().st_dev, entry.status().st_ino});
		if(asked != wanted.names.end()) asked->second.push_back(entry.path());
	});
	wanted.where = whereLooked(seen, root) + walk.unseenWords("");
}

std::string hardLinkNames::text(const std::string& path, const struct stat& status) const {
	const std::string real = realPath(path);
	const std::string root = searchRoot(real);
	const unsigned long long others = status.st_nlink - 1;
	const std::string ofOthers = " of the other " + std::to_string(others);
	const std::optional<struct stat> rootStatus = files::linkStatus(root);
	if(!rootStatus || rootStatus->st_dev != status.st_dev) {
		return "could not look for the other " + std::to_string(others) + ": " + root + " is on another filesystem";
	}
	const auto looked = searches.find(root);
	if(looked == searches.end()) return "could not look for the other " + std::to_string(others);
	const auto& [names, where] = looked->second;
	Strings found;
	const auto met = names.find({status.st_dev, status.st_ino});
	if(met != names.end()) {
		for(const std::string& name : met->second) {
			if(name != real) found.push_back(shownPath::of(name));
		}
	}
	if(found.empty()) return "none" + ofOthers + " found " + where + "; they lie outside it";
	if(found.size() >= others) return everyName(ownName(path, status), found) + " (found " + where + ")";
	return briefList::of(found) + " (" + std::to_string(found.size()) + ofOthers
		+ " found " + where + "; the rest lie outside it)";
}
