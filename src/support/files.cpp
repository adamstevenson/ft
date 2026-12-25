#include "files.h"

#include "byteStream.h"
#include "fail.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <glob.h>
#include <sys/time.h>
#include <unistd.h>

namespace {
	constexpr std::size_t SMALLEST_READ = 4096;
	// Each thread has its own.
	thread_local std::string problem = "no reason given";

	// 0 from a system call is success; anything else leaves its reason.
	bool succeeded(int result) {
		if(result == 0) return true;
		files::setSystemProblem();
		return false;
	}

	// Closes a file that was written; false when the write failed, or fails only now, as one over a quota does.
	bool closeWritten(int descriptor, bool isWritten) {
		if(isWritten) return succeeded(::close(descriptor));
		::close(descriptor);
		return false;
	}

	bool writeAll(int descriptor, std::string_view bytes) {
		while(!bytes.empty()) {
			const ssize_t written = ::write(descriptor, bytes.data(), bytes.size());
			if(written < 0 && errno == EINTR) continue;
			if(written < 0) {
				files::setSystemProblem();
				return false;
			}
			bytes.remove_prefix(static_cast<std::size_t>(written));
		}
		return true;
	}

	bool writeOpened(const std::string& path, std::string_view bytes, int flags) {
		const int descriptor = ::open(path.c_str(), flags | O_WRONLY | O_CREAT | O_CLOEXEC, 0666);
		if(descriptor < 0) {
			files::setSystemProblem();
			return false;
		}
		return closeWritten(descriptor, writeAll(descriptor, bytes));
	}

	// The flags say what becomes of a file that is there; the mode is that of a new one.
	bool copyOpening(const std::string& from, const std::string& to, int flags, mode_t mode) {
		const std::unique_ptr<byteStream> source = byteStream::ofFile(from);
		if(!source) return false;
		const int target = ::open(to.c_str(), flags | O_WRONLY | O_CREAT | O_CLOEXEC, mode);
		if(target < 0) {
			files::setSystemProblem();
			return false;
		}
		bool isCopied = true;
		while(isCopied) {
			const std::string_view bytes = source->chunk();
			if(bytes.empty()) break;
			isCopied = writeAll(target, bytes);
		}
		return closeWritten(target, isCopied && source->isSound());
	}

	// Into a text sized once from the file's own size, so a large file is held once and never copied. A file
	// that gives no size, as one under /proc, is read until it ends.
	bool readInto(std::string& bytes, int descriptor, long long offset, std::size_t length) {
		struct stat found = {};
		if(::fstat(descriptor, &found) == 0 && S_ISDIR(found.st_mode)) {
			files::setProblem(std::strerror(EISDIR));
			return false;
		}
		if(offset > 0 && ::lseek(descriptor, static_cast<off_t>(offset), SEEK_SET) < 0) {
			files::setSystemProblem();
			return false;
		}
		const std::size_t expected = static_cast<std::size_t>(std::max(0LL, static_cast<long long>(found.st_size) - offset));
		const bool isSizeKnown = expected > 0 && S_ISREG(found.st_mode);
		std::size_t held = 0;
		bytes.resize(std::min(length, std::max(expected + 1, SMALLEST_READ)));
		while(held < length) {
			if(held == bytes.size()) bytes.resize(std::min(length, held * 2));
			const ssize_t received = ::read(descriptor, bytes.data() + held, bytes.size() - held);
			if(received < 0 && errno == EINTR) continue;
			if(received < 0) {
				files::setSystemProblem();
				return false;
			}
			if(received == 0) break;
			held += static_cast<std::size_t>(received);
			if(isSizeKnown && held == expected) break;
		}
		bytes.resize(held);
		return true;
	}

	std::string withoutTrailingSlashes(std::string_view path) {
		return text::trimRight(path, "/");
	}

	// glob() calls itself for each folder of a pattern from the first wildcard on, with over 1 KB of stack each time.
	void requireShallowPattern(const std::string& pattern) {
		constexpr long long MOST_FOLDERS = 200;
		const std::string_view fromWildcard = std::string_view(pattern).substr(std::min(pattern.size(),
			pattern.find_first_of("*?[")));
		const long long folders = text::countOf(fromWildcard, "/");
		if(folders <= MOST_FOLDERS) return;
		fail("a pattern may have " + std::to_string(MOST_FOLDERS)
			+ " folders from its first wildcard on, and this one has " + std::to_string(folders));
	}

	bool hasWildcard(const std::string& name) {
		return name.find_first_of("*?[") != text::npos;
	}

	Strings segmentsOf(const std::string& path) {
		Strings segments = text::split("/", path);
		std::erase(segments, "");
		return segments;
	}

	// Whether a wildcard of the pattern stands for . or .. in the path. glob() takes both for .*, which bash does not:
	// chmod -R '.*' would reach the folder above.
	bool isDotForWildcard(const std::string& path, const Strings& pattern) {
		const Strings segments = segmentsOf(path);
		const std::size_t count = std::min(segments.size(), pattern.size());
		for(std::size_t place = 0; place < count; place++) {
			const bool isDot = segments[place] == "." || segments[place] == "..";
			if(isDot && hasWildcard(pattern[place])) return true;
		}
		return false;
	}

	// The folders glob() was refused. It hands them to a plain function, which can reach no other place.
	thread_local Strings unopened;

	int noteUnopened(const char* folder, int reason) {
		if(reason == EACCES || reason == EPERM) unopened.emplace_back(folder);
		return 0;
	}

	// What the pattern matches, and in unopened the folders it could not look into.
	Strings globbed(const std::string& pattern) {
		unopened.clear();
		const Strings segments = segmentsOf(pattern);
		Strings paths;
		glob_t found;
		if(::glob(pattern.c_str(), 0, noteUnopened, &found) == 0) {
			for(std::size_t index = 0; index < found.gl_pathc; index++) {
				std::string path = found.gl_pathv[index];
				if(pattern.ends_with('/') && path != "/") path = withoutTrailingSlashes(path);
				if(!isDotForWildcard(path, segments)) paths.push_back(std::move(path));
			}
		}
		::globfree(&found);
		return paths;
	}

	// The folders a wildcard matched that may not be entered, where a plain name follows it, as in */in/*.txt. glob()
	// takes such a name for one that is not there.
	Strings notEntered(const std::string& pattern) {
		Strings folders;
		for(std::size_t slash = pattern.find('/'); slash != text::npos; slash = pattern.find('/', slash + 1)) {
			const std::string before = pattern.substr(0, slash);
			const std::string next = pattern.substr(slash + 1, pattern.find('/', slash + 1) - slash - 1);
			if(next.empty() || hasWildcard(next) || !hasWildcard(files::nameOf(before))) continue;
			for(const std::string& path : globbed(before)) {
				if(files::isFolder(path) && !files::isExecutable(path)) folders.push_back(path);
			}
		}
		return folders;
	}

	// The path itself, or the folder above it that hides whether it is there.
	std::string nearestSeen(std::string path) {
		while(!files::exists(path) && files::folderOf(path) != path) path = files::folderOf(path);
		return path;
	}

	// The path's folders that are not there, the innermost first.
	Strings missingParents(const std::string& path) {
		Strings missing;
		std::string below = path;
		std::string folder = files::folderOf(path);
		while(!folder.empty() && folder != below && !files::exists(folder)) {
			missing.push_back(folder);
			below = folder;
			folder = files::folderOf(folder);
		}
		return missing;
	}

	// A . or .. in the path, or another process, can have made it since.
	bool madeOrThere(const std::string& folder, mode_t mode) {
		return succeeded(::mkdir(folder.c_str(), mode)) || files::isFolder(folder);
	}
}

const std::string& files::lastProblem() {
	return problem;
}

void files::setProblem(const std::string& reason) {
	problem = reason;
}

void files::setSystemProblem() {
	problem = std::strerror(errno);
}

std::optional<struct stat> files::status(const std::string& path) {
	struct stat found;
	if(!succeeded(::stat(path.c_str(), &found))) return std::nullopt;
	return found;
}

std::optional<struct stat> files::linkStatus(const std::string& path) {
	struct stat found;
	if(!succeeded(::lstat(path.c_str(), &found))) return std::nullopt;
	return found;
}

bool files::exists(const std::string& path) {
	struct stat found;
	return ::stat(path.c_str(), &found) == 0;
}

bool files::isFile(const std::string& path) {
	struct stat found;
	return ::stat(path.c_str(), &found) == 0 && S_ISREG(found.st_mode);
}

bool files::isFolder(const std::string& path) {
	struct stat found;
	return ::stat(path.c_str(), &found) == 0 && S_ISDIR(found.st_mode);
}

bool files::isLink(const std::string& path) {
	struct stat found;
	return ::lstat(path.c_str(), &found) == 0 && S_ISLNK(found.st_mode);
}

bool files::isReadable(const std::string& path) {
	if(::access(path.c_str(), R_OK) != 0) return false;
	// In a sandbox the mode of a folder may allow what the system refuses, and only opening it tells.
	const int folder = ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if(folder < 0) return errno == ENOTDIR;
	::close(folder);
	return true;
}

bool files::isWritable(const std::string& path) {
	return ::access(path.c_str(), W_OK) == 0;
}

bool files::isExecutable(const std::string& path) {
	return ::access(path.c_str(), X_OK) == 0;
}

long long files::size(const std::string& path) {
	const std::optional<struct stat> found = status(path);
	if(!found) return 0;
	return static_cast<long long>(found->st_size);
}

long long files::modified(const std::string& path) {
	const std::optional<struct stat> found = status(path);
	if(!found) return 0;
	return static_cast<long long>(found->st_mtime);
}

std::string files::folderOf(std::string_view path) {
	if(path.empty()) return "";
	const std::string trimmed = withoutTrailingSlashes(path);
	if(trimmed.empty()) return "/";
	const std::size_t slash = trimmed.rfind('/');
	if(slash == text::npos) return ".";
	const std::string folder = withoutTrailingSlashes(trimmed.substr(0, slash));
	if(folder.empty()) return "/";
	return folder;
}

std::string files::nameOf(std::string_view path) {
	const std::string trimmed = withoutTrailingSlashes(path);
	const std::size_t slash = trimmed.rfind('/');
	if(slash == text::npos) return trimmed;
	return trimmed.substr(slash + 1);
}

std::string files::below(std::string_view folder, std::string_view path) {
	if(folder.empty()) return "";
	const std::string inside = withoutTrailingSlashes(folder) + "/";
	if(!path.starts_with(inside)) return "";
	return std::string(path.substr(inside.size()));
}

bool files::isInside(std::string_view path, std::string_view folder) {
	return !below(folder, path).empty();
}

bool files::isAtOrInside(std::string_view path, std::string_view folder) {
	return path == folder || isInside(path, folder);
}

std::string files::stemOf(std::string_view path) {
	const std::string name = nameOf(path);
	return name.substr(0, name.rfind('.'));
}

std::string files::extensionOf(std::string_view path) {
	const std::string name = nameOf(path);
	const std::size_t dot = name.rfind('.');
	if(dot == text::npos) return "";
	return name.substr(dot + 1);
}

std::optional<std::string> files::resolved(const std::string& path) {
	std::string asked = path;
	if(asked.empty()) asked = ".";
	char* found = ::realpath(asked.c_str(), nullptr);
	if(found == nullptr) {
		setSystemProblem();
		return std::nullopt;
	}
	const std::string absolute = found;
	std::free(found);
	return absolute;
}

std::optional<std::string> files::linkTarget(const std::string& path) {
	char buffer[PATH_MAX];
	const ssize_t length = ::readlink(path.c_str(), buffer, sizeof(buffer));
	if(length < 0) {
		setSystemProblem();
		return std::nullopt;
	}
	return std::string(buffer, static_cast<std::size_t>(length));
}

std::string files::currentFolder() {
	char buffer[PATH_MAX];
	if(::getcwd(buffer, sizeof(buffer)) == nullptr) return "";
	return buffer;
}

std::string files::temporaryFolder() {
	const char* named = std::getenv("TMPDIR");
	if(named == nullptr || *named == '\0') return "/tmp";
	if(std::string_view(named) == "/") return "/";
	return withoutTrailingSlashes(named);
}

std::optional<std::string> files::read(const std::string& path) {
	return readPart(path, 0, SIZE_MAX);
}

std::optional<std::string> files::readPart(const std::string& path, long long offset, std::size_t length) {
	const int descriptor = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
	if(descriptor < 0) {
		setSystemProblem();
		return std::nullopt;
	}
	std::string bytes;
	const bool isRead = readInto(bytes, descriptor, offset, length);
	::close(descriptor);
	if(!isRead) return std::nullopt;
	return bytes;
}

std::optional<std::string> files::readOpened(int descriptor) {
	std::string bytes;
	if(!readInto(bytes, descriptor, 0, SIZE_MAX)) return std::nullopt;
	return bytes;
}

bool files::write(const std::string& path, std::string_view bytes) {
	return writeOpened(path, bytes, O_TRUNC);
}

bool files::append(const std::string& path, std::string_view bytes) {
	return writeOpened(path, bytes, O_APPEND);
}

bool files::copy(const std::string& from, const std::string& to) {
	return copyOpening(from, to, O_TRUNC, 0666);
}

bool files::copyToNew(const std::string& from, const std::string& to) {
	const std::optional<struct stat> found = status(from);
	if(!found) return false;
	return copyOpening(from, to, O_EXCL, found->st_mode & 0777);
}

std::optional<std::vector<files::entry>> files::entries(const std::string& folder) {
	DIR* opened = ::opendir(folder.c_str());
	if(opened == nullptr) {
		setSystemProblem();
		return std::nullopt;
	}
	std::vector<entry> listed;
	// readdir() answers nothing at the end and for a failure alike, which only errno tells apart.
	errno = 0;
	while(const dirent* found = ::readdir(opened)) {
		const std::string_view name = found->d_name;
		if(name != "." && name != "..") listed.push_back({std::string(name), static_cast<mode_t>(DTTOIF(found->d_type))});
		errno = 0;
	}
	const bool isWhole = succeeded(errno);
	::closedir(opened);
	if(!isWhole) return std::nullopt;
	std::sort(listed.begin(), listed.end(), [](const entry& left, const entry& right) { return left.name < right.name; });
	return listed;
}

std::optional<Strings> files::names(const std::string& folder) {
	std::optional<std::vector<entry>> listed = entries(folder);
	if(!listed) return std::nullopt;
	Strings names;
	names.reserve(listed->size());
	for(entry& entry : *listed) names.push_back(std::move(entry.name));
	return names;
}

Strings files::matching(const std::string& pattern) {
	requireShallowPattern(pattern);
	Strings paths = globbed(pattern);
	std::sort(paths.begin(), paths.end());
	return paths;
}

Strings files::matching(const std::string& pattern, Strings& closed) {
	const Strings paths = matching(pattern);
	Strings refused = unopened;
	const Strings unentered = notEntered(pattern);
	refused.insert(refused.end(), unentered.begin(), unentered.end());
	for(const std::string& folder : refused) {
		const std::string seen = nearestSeen(folder);
		if(!text::isOneOf(seen, closed)) closed.push_back(seen);
	}
	return paths;
}

bool files::makeFolder(const std::string& path, mode_t mode, bool withParents) {
	if(!withParents) return succeeded(::mkdir(path.c_str(), mode));
	// Tried first, as the system refuses a path that is too long at once, whatever number of folders it names.
	if(madeOrThere(path, mode)) return true;
	if(errno != ENOENT) return false;
	const Strings missing = missingParents(path);
	const bool hasParents = std::all_of(missing.rbegin(), missing.rend(),
		[mode](const std::string& folder) { return madeOrThere(folder, mode); });
	return hasParents && madeOrThere(path, mode);
}

bool files::removeFile(const std::string& path) {
	return succeeded(::unlink(path.c_str()));
}

bool files::removeFolder(const std::string& path) {
	return succeeded(::rmdir(path.c_str()));
}

bool files::rename(const std::string& from, const std::string& to) {
	return succeeded(::rename(from.c_str(), to.c_str()));
}

bool files::makeLink(const std::string& target, const std::string& link) {
	return succeeded(::symlink(target.c_str(), link.c_str()));
}

bool files::setMode(const std::string& path, mode_t mode) {
	return succeeded(::chmod(path.c_str(), mode));
}

bool files::setTimes(const std::string& path, long long modified) {
	struct timeval times[2] = {};
	times[0].tv_sec = static_cast<time_t>(modified);
	times[1].tv_sec = static_cast<time_t>(modified);
	return succeeded(::utimes(path.c_str(), times));
}

std::string files::newTemporary(const std::string& folder, const std::string& prefix) {
	std::string path = withoutTrailingSlashes(folder) + "/" + prefix + "XXXXXX";
	const int descriptor = ::mkstemp(path.data());
	if(descriptor < 0) {
		setSystemProblem();
		return "";
	}
	::close(descriptor);
	return path;
}
