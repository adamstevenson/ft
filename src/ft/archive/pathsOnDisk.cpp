#include "pathsOnDisk.h"

#include "files.h"
#include "pathKind.h"

#include <algorithm>

pathsOnDisk::pathsOnDisk(const std::string& top) : top(top) {
	// The folder extracted into may be a link to one.
	kinds.push_back(kind::missing);
	if(files::isFolder(top)) kinds[TOP] = kind::folder;
}

pathsOnDisk::kind pathsOnDisk::kindOf(const std::string& name) {
	trail way(*this);
	for(std::size_t start = 0, slash = name.find('/'); slash != text::npos; slash = name.find('/', start)) {
		way.enter(name.substr(start, slash - start));
		if(!way.isAt(kind::folder)) return kind::missing;
		start = slash + 1;
	}
	if(!way.isAt(kind::folder)) return kind::missing;
	return asked(name);
}

std::string pathsOnDisk::firstAbove(const std::string& name, const std::vector<kind>& wanted) {
	trail way(*this);
	for(std::size_t start = 0, slash = name.find('/'); slash != text::npos; slash = name.find('/', start)) {
		way.enter(name.substr(start, slash - start));
		if(std::ranges::any_of(wanted, [&](kind each) { return way.isAt(each); })) return way.path();
		if(way.isAt(kind::missing)) return "";
		start = slash + 1;
	}
	return "";
}

std::size_t pathsOnDisk::numberOf(std::size_t folder, const std::string& name, const std::string& path) {
	const auto [number, isNew] = numbers.try_emplace(std::to_string(folder) + "/" + name, kinds.size());
	if(!isNew) return number->second;
	kind found = kind::missing;
	if(kinds[folder] == kind::folder) found = asked(path);
	kinds.push_back(found);
	return number->second;
}

pathsOnDisk::kind pathsOnDisk::asked(const std::string& name) const {
	const std::optional<struct stat> status = files::linkStatus(top + "/" + name);
	if(!status) return kind::missing;
	if(pathKind::isFolder(*status)) return kind::folder;
	if(pathKind::isLink(*status)) return kind::link;
	return kind::other;
}

void pathsOnDisk::trail::enter(const std::string& folder) {
	if(!ownPath.empty()) ownPath += "/";
	ownPath += folder;
	way.push_back(paths.numberOf(way.back(), folder, ownPath));
}

void pathsOnDisk::trail::leave() {
	way.pop_back();
	ownPath.resize(ownPath.find_last_of('/') + 1);
	if(!ownPath.empty()) ownPath.pop_back();
}

bool pathsOnDisk::trail::isAt(kind wanted) const {
	return paths.kinds[way.back()] == wanted;
}
