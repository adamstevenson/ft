#include "givenFiles.h"

#include "absentPaths.h"
#include "caseMisses.h"
#include "excludeList.h"
#include "fail.h"
#include "fileTree.h"
#include "givenPath.h"
#include "pathGlob.h"

Strings givenFiles::expandInto(const Strings& given, caseMisses& misses) {
	excludeList nothing;
	return expandInto(given, misses, nothing);
}

Strings givenFiles::expandInto(const Strings& given, caseMisses& misses, excludeList& excluded) {
	Strings paths;
	for(const std::string& written : given) {
		const std::string path = givenPath::tidy(written);
		if(fileTree::occupied(path) || !pathGlob::isPattern(path)) {
			paths.push_back(path);
			continue;
		}
		for(const std::string& matched : pathGlob::expandNoting(written, misses)) {
			if(!excluded.excludesFound(matched, path)) paths.push_back(matched);
		}
	}
	return paths;
}

Strings givenFiles::existing(const Strings& given, caseMisses& misses) {
	excludeList nothing;
	return existing(given, misses, nothing);
}

Strings givenFiles::existing(const Strings& given, caseMisses& misses, excludeList& excluded) {
	const Strings paths = expandInto(given, misses, excluded);
	for(const std::string& path : paths) {
		if(!fileTree::occupied(path)) fail(absentPaths::words({path}));
	}
	return paths;
}
