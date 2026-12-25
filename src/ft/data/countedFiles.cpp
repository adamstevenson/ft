#include "countedFiles.h"

#include "decodedFile.h"
#include "distinctPlaces.h"
#include "fail.h"
#include "files.h"
#include "pathGlob.h"
#include "shownPath.h"

#include <unordered_set>

countedFiles::countedFiles(const Strings& given) {
	for(const std::string& path : given) addAllFrom(path);
	dropRepeats();
}

// A path with * ? or [ that names no file is a glob, expanded here as grep and ls expand theirs, since the MCP face
// hands paths over with no shell. A folder it matches holds no lines to count and is passed over; a glob that matches
// no file is an error.
void countedFiles::addAllFrom(const std::string& path) {
	if(files::isFolder(path)) {
		addTextFilesBelow(path);
		return;
	}
	if(files::exists(path) || !pathGlob::isPattern(path)) {
		found.push_back(path);
		return;
	}
	for(const std::string& matched : pathGlob::expandNoting(path, globCaseMisses)) {
		if(files::isFile(matched)) found.push_back(matched);
	}
}

void countedFiles::addTextFilesBelow(const std::string& folder) {
	const std::size_t before = found.size();
	for(const std::string& path : pathGlob::expand(text::trimRight(folder, "/") + "/**")) {
		if(files::isFile(path) && decodedFile::holdsText(path)) found.push_back(path);
	}
	if(found.size() == before) fail(shownPath::marked(folder) + " holds no text file, nor does a folder below it");
}

// The lines of a file that two of the paths lead to would count twice.
void countedFiles::dropRepeats() {
	if(found.size() < 2) return;
	const distinctPlaces places;
	std::unordered_set<std::string> met;
	std::erase_if(found, [&](const std::string& path) { return !met.insert(places.reached(path)).second; });
}
