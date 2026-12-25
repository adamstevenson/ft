#include "fileTree.h"

#include "fail.h"
#include "files.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>
#include <climits>
#include <fcntl.h>
#include <ranges>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {
	// PATH_MAX counts the NUL at the end.
	constexpr long long LONGEST_PATH = PATH_MAX - 1;
	constexpr std::size_t SHOWN_OF_LONG_PATH = 60;

	long long longestNameIn(const std::string& path) {
		long long longest = 0;
		for(const std::string& name : text::split("/", path)) longest = std::max<long long>(longest, std::ssize(name));
		return longest;
	}

	// Some filesystems count letters and not bytes, so the one the path goes to is asked.
	void requireCreatableNames(const std::string& path) {
		const long long length = longestNameIn(path);
		if(length <= NAME_MAX) return;
		const long long most = ::pathconf(fileTree::nearestExisting(path).c_str(), _PC_NAME_MAX);
		if(length <= most) return;
		fail("the path " + shownPath::onOneLine(utf8Text::clipped(path, SHOWN_OF_LONG_PATH)) + " has a name of "
			+ quantity::readable(length, "byte", "bytes") + " in it, and the system takes at most "
			+ quantity::readable(std::max<long long>(most, NAME_MAX), "byte", "bytes")
			+ " for one; nothing was created");
	}

	// 0 where the system does not tell its mounts apart.
	unsigned long long mountOf([[maybe_unused]] const std::string& path) {
#ifdef STATX_MNT_ID
		struct statx status = {};
		const bool isKnown = ::statx(AT_FDCWD, path.c_str(), AT_SYMLINK_NOFOLLOW, STATX_MNT_ID, &status) == 0;
		if(isKnown && (status.stx_mask & STATX_MNT_ID) != 0) return status.stx_mnt_id;
#endif
		return 0;
	}

	bool isRemoved(const std::string& path, bool isFolder) {
		if(isFolder) return files::removeFolder(path);
		return files::removeFile(path);
	}
}

bool fileTree::occupied(const std::string& path) {
	return files::linkStatus(path).has_value();
}

bool fileTree::isFolder(const std::string& path) {
	const std::optional<struct stat> status = files::linkStatus(path);
	return status && S_ISDIR(status->st_mode);
}

std::string fileTree::located(const std::string& path) {
	std::string folder = files::folderOf(path);
	std::string rest = files::nameOf(path);
	std::optional<std::string> real = files::resolved(folder);
	while(!real && files::folderOf(folder) != folder) {
		rest = files::nameOf(folder) + "/" + rest;
		folder = files::folderOf(folder);
		real = files::resolved(folder);
	}
	return text::trimRight(real.value_or(""), "/") + "/" + rest;
}

std::string fileTree::shortEnough(const std::string& path) {
	if(std::ssize(path) <= LONGEST_PATH) return path;
	const std::size_t slash = path.rfind('/', LONGEST_PATH);
	if(slash == text::npos) return ".";
	const std::string folder = text::trimRight(path.substr(0, slash), "/");
	if(folder.empty()) return "/";
	return folder;
}

std::string fileTree::nearestExisting(std::string path) {
	while(!occupied(path) && files::folderOf(path) != path) path = files::folderOf(path);
	return path;
}

void fileTree::requireCreatableLength(const std::string& path) {
	const long long length = std::ssize(path);
	if(length <= LONGEST_PATH) return requireCreatableNames(path);
	// Whole, as its base can be what makes it too long.
	fail("the path " + utf8Text::clipped(path, SHOWN_OF_LONG_PATH) + " has "
		+ quantity::readable(length, "byte", "bytes") + ", and the system takes at most "
		+ quantity::readable(LONGEST_PATH, "byte", "bytes") + "; nothing was created");
}

bool fileTree::sameMount(const std::string& path, const std::string& folder) {
	const std::optional<struct stat> own = files::linkStatus(path);
	const std::optional<struct stat> other = files::status(folder);
	if(!own || !other || own->st_dev != other->st_dev) return false;
	return mountOf(files::folderOf(path) + "/.") == mountOf(folder + "/.");
}

Strings fileTree::entries(const std::string& folder) {
	const std::optional<Strings> names = files::names(folder);
	if(!names) fail("cannot read the folder " + shownPath::of(folder) + ": " + files::lastProblem());
	return *names;
}

void fileTree::removeOriginal(const std::string& path) {
	const std::string problem = removeTree(path);
	if(problem.empty()) return;
	fail("copied, but cannot remove the original " + shownPath::of(path) + ": " + problem);
}

std::string fileTree::removeTree(const std::string& path) {
	struct doomedPath {
		std::string path;
		bool isEmptiedFolder = false;
	};
	// What a folder holds stands after it, so that it is gone when the folder's turn comes again.
	std::vector<doomedPath> doomed = {{path}};
	while(!doomed.empty()) {
		const auto [next, isEmptiedFolder] = doomed.back();
		if(isEmptiedFolder || !isFolder(next)) {
			if(!isRemoved(next, isEmptiedFolder)) return files::lastProblem();
			doomed.pop_back();
			continue;
		}
		doomed.back().isEmptiedFolder = true;
		const std::optional<Strings> names = files::names(next);
		if(!names) return files::lastProblem();
		for(const std::string& name : *names | std::views::reverse) doomed.push_back({next + "/" + name});
	}
	return "";
}
