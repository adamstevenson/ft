#include "searchedArea.h"

#include "files.h"
#include "nameGlobs.h"
#include "pathGlob.h"

#include <unordered_map>

namespace {
	const std::string ANY_DEPTH = "**/";

	Strings joined(Strings first, const Strings& second) {
		first.insert(first.end(), second.begin(), second.end());
		return first;
	}

	// The folder a ** glob is searched from, '' for a glob without one.
	std::string folderAbove(const std::string& glob) {
		if(text::startsWith(glob, ANY_DEPTH)) return ".";
		const std::size_t place = glob.find("/" + ANY_DEPTH);
		if(place == text::npos) return "";
		return glob.substr(0, place);
	}
}

void searchedArea::addGlob(const std::string& glob) {
	const std::string folder = folderAbove(glob);
	if(folder.empty() || pathGlob::isPattern(folder)) return;
	globs.push_back(glob);
	globFolders.push_back(folder);
}

Strings searchedArea::folders() const {
	return joined(wholeFolders, globFolders);
}

Strings searchedArea::asGiven() const {
	return joined(wholeFolders, globs);
}

Strings searchedArea::realSettled() const {
	// Thousands of paths lie in a few folders, and each resolving asks the disk.
	std::unordered_map<std::string, std::string> realFolders;
	Strings real;
	for(const std::string& path : settled) {
		const std::string folder = files::folderOf(path);
		const auto [known, isNew] = realFolders.try_emplace(folder);
		if(isNew) known->second = files::resolved(folder).value_or("");
		real.push_back(known->second + "/" + files::nameOf(path));
	}
	return real;
}

Strings searchedArea::namesAsked(const Strings& includes) const {
	if(!includes.empty() || !wholeFolders.empty()) return includes;
	Strings names;
	for(const std::string& glob : globs) {
		const Strings expanded = nameGlobs::expanded(files::nameOf(glob));
		names.insert(names.end(), expanded.begin(), expanded.end());
	}
	return names;
}
