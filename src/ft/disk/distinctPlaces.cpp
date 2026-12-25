#include "distinctPlaces.h"

#include "files.h"

bool distinctPlaces::overlap(const Strings& paths) {
	const distinctPlaces unresolved;
	std::unordered_set<std::string> places;
	for(const std::string& path : paths) {
		const std::optional<std::string> target = files::resolved(path);
		if(target && !places.insert(*target).second) return true;
		// A walk can meet the link itself too, wherever it leads, if anywhere.
		if((files::isLink(path) || !target) && !places.insert(unresolved.of(path)).second) return true;
	}
	for(const std::string& place : places) {
		std::string folder = place;
		while(folder.size() > 1) {
			folder = files::folderOf(folder);
			if(places.contains(folder)) return true;
		}
	}
	return false;
}

std::string distinctPlaces::of(const std::string& path) const {
	const auto [folder, isNew] = folders.try_emplace(files::folderOf(path));
	if(isNew) folder->second = text::trimRight(files::resolved(folder->first).value_or(folder->first), "/");
	return folder->second + "/" + files::nameOf(path);
}

std::string distinctPlaces::reached(const std::string& path) const {
	if(files::isLink(path)) return files::resolved(path).value_or(of(path));
	return of(path);
}
