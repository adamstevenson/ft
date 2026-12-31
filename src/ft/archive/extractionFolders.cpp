#include "extractionFolders.h"

#include "fail.h"
#include "files.h"
#include "shownPath.h"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
	// Far fewer than a process may have open, and enough to go up and down a usual tree without opening any again.
	constexpr std::size_t MOST_OPEN = 64;
	// Down to this many folders a path is walked faster than that of a descriptor.
	constexpr std::size_t SHORT_WAY = 16;
	constexpr mode_t USUAL_MODE = 0777;
	// A folder that may be entered but not read is written into as well, where the system can open one so.
#if defined(O_PATH)
	constexpr int TO_ENTER = O_PATH;
#elif defined(O_SEARCH)
	constexpr int TO_ENTER = O_SEARCH;
#else
	constexpr int TO_ENTER = O_RDONLY;
#endif

	int openedIn(int folder, const std::string& name, int more) {
		return ::openat(folder, name.c_str(), TO_ENTER | O_DIRECTORY | O_CLOEXEC | more);
	}

	std::string pathOf(int descriptor) {
		return "/proc/self/fd/" + std::to_string(descriptor);
	}

	bool leadsTo(const std::string& path, int descriptor) {
		struct stat own = {};
		if(::fstat(descriptor, &own) != 0) return false;
		const std::optional<struct stat> found = files::status(path);
		return found && found->st_dev == own.st_dev && found->st_ino == own.st_ino;
	}

	// archiveSafety refuses both before anything is written. pathInUse() trusts each folder opened, so none may be
	// opened by a name that leads up, or that the system would end at a NUL.
	void requireFolderName(const std::string& name) {
		if(name != ".." && name.find('\0') == text::npos) return;
		fail(shownPath::onOneLine(name) + " is no name of a folder, and nothing is extracted through it");
	}

	bool isLinkIn(int folder, const std::string& name) {
		struct stat status = {};
		return ::fstatat(folder, name.c_str(), &status, AT_SYMLINK_NOFOLLOW) == 0 && S_ISLNK(status.st_mode);
	}
}

extractionFolders::extractionFolders(const std::string& top, const folderModes& modes)
	: top(top), modes(modes), topDescriptor(openedIn(AT_FDCWD, top, 0)) {
	if(topDescriptor < 0) {
		files::setSystemProblem();
		fail("cannot enter " + shownPath::of(top) + ": " + files::lastProblem());
	}
	goesByDescriptor = leadsTo(pathOf(topDescriptor), topDescriptor);
}

extractionFolders::~extractionFolders() {
	leaveBelow(0);
	::close(topDescriptor);
}

std::string extractionFolders::made(const std::string& name) {
	enter(name, true);
	return pathInUse();
}

std::string extractionFolders::entered(const std::string& name) {
	if(!enter(name, false)) return "";
	return pathInUse();
}

std::string extractionFolders::placeOf(const std::string& name) {
	enter(name.substr(0, name.rfind('/') + 1), true);
	return pathInUse() + "/" + files::nameOf(name);
}

std::string extractionFolders::standing(const std::string& name) {
	if(!enter(name.substr(0, name.rfind('/') + 1), false)) return "";
	return pathInUse() + "/" + files::nameOf(name);
}

bool extractionFolders::enter(const std::string& folder, bool makesMissing) {
	Strings names = text::split("/", folder);
	std::erase(names, "");
	const auto parting = std::ranges::mismatch(way, names, {}, &openFolder::name);
	leaveBelow(static_cast<std::size_t>(parting.in1 - way.begin()));
	// The way back up led to one that was closed.
	if(!way.empty() && way.back().descriptor < 0) leaveBelow(0);
	const std::size_t depth = names.size();
	while(way.size() < depth) {
		const std::string& name = names[way.size()];
		const int descriptor = opened(name, makesMissing);
		if(descriptor < 0) return false;
		way.push_back({name, descriptor});
		if(way.size() <= MOST_OPEN) continue;
		int& oldest = way[way.size() - MOST_OPEN - 1].descriptor;
		if(oldest >= 0) ::close(oldest);
		oldest = -1;
	}
	return true;
}

void extractionFolders::leaveBelow(std::size_t depth) {
	while(way.size() > depth) {
		if(way.back().descriptor >= 0) ::close(way.back().descriptor);
		way.pop_back();
	}
}

int extractionFolders::descriptorInUse() const {
	if(way.empty()) return topDescriptor;
	return way.back().descriptor;
}

std::string extractionFolders::shownWay() const {
	std::string path = top;
	for(const openFolder& folder : way) path += "/" + folder.name;
	return path;
}

int extractionFolders::opened(const std::string& name, bool makesMissing) const {
	requireFolderName(name);
	const int parent = descriptorInUse();
	int descriptor = openedIn(parent, name, O_NOFOLLOW);
	if(descriptor < 0 && errno == ENOENT) {
		if(!makesMissing) return -1;
		// Another process may make it first.
		const bool isThere = ::mkdirat(parent, name.c_str(), modeToMake(name)) == 0 || errno == EEXIST;
		if(isThere) descriptor = openedIn(parent, name, O_NOFOLLOW);
	}
	if(descriptor >= 0) return descriptor;
	files::setSystemProblem();
	const std::string shown = shownPath::of(shownWay() + "/" + name);
	if(isLinkIn(parent, name)) fail(shown + " has become a link, and nothing is extracted through one");
	fail("cannot create " + shown + ": " + files::lastProblem());
}

mode_t extractionFolders::modeToMake(const std::string& name) const {
	if(modes.empty()) return USUAL_MODE;
	std::string path;
	for(const openFolder& folder : way) path += folder.name + "/";
	const auto own = modes.find(path + name);
	if(own == modes.end()) return USUAL_MODE;
	return own->second;
}

std::string extractionFolders::pathInUse() const {
	const int descriptor = descriptorInUse();
	if(goesByDescriptor && way.size() > SHORT_WAY) return pathOf(descriptor);
	const std::string path = shownWay();
	if(leadsTo(path, descriptor)) return path;
	fail(shownPath::of(path) + " has been replaced since the extraction began, and nothing is written through it");
}
