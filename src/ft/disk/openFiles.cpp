#include "openFiles.h"

#include "allocatedSize.h"
#include "deviceNumber.h"
#include "files.h"
#include "procTable.h"
#include "regex.h"
#include "shownPath.h"
#include "toolMentions.h"
#include "wording.h"

#include <cstdlib>
#include <map>
#include <unistd.h>
#include <unordered_map>

namespace {
	constexpr unsigned long APPEND = 02000;
	const std::string WORKING_FOLDER = "cwd";
	// Memory, not disk: a deleted memfd or /dev/shm file frees no disk space when its holder ends.
	const std::string MEMORY_BACKED = "~^/(memfd:|dev/)~";
	const std::string OPEN_FLAGS = "~^flags:\\s+([0-7]+)~m";
	const std::string LOCK_LINE = "~^\\d+:\\s+(->\\s+)?(\\w+)\\s+\\w+\\s+(\\w+)\\s+"
		"(-?\\d+)\\s+([0-9a-f]+:[0-9a-f]+:\\d+)\\s~";

	// An open file description lock (OFDLCK) belongs to a descriptor, not a process, and shows pid -1.
	std::string holderOf(const fileLock& lock) {
		if(lock.pid < 0) return "a shared descriptor";
		return "pid " + std::to_string(lock.pid);
	}

	// Its size, or for a sparse file what the disk holds of it.
	long long spaceOf(const struct stat& status) {
		const long long size = static_cast<long long>(status.st_size);
		const long long allocated = allocatedSize::of(status);
		if(allocatedSize::isSparse(size, allocated)) return allocated;
		return size;
	}
}

openFiles openFiles::scan(long long descriptorLimit) {
	openFiles scan;
	const long long own = ::getpid();
	long long read = 0;
	for(const long long pid : procTable::pids()) {
		if(read >= descriptorLimit) break;
		if(pid == own || procTable::commandLine(pid).empty()) continue;
		const std::string folder = procTable::pathOf(pid, "fd");
		const std::optional<Strings> descriptors = files::names(folder);
		if(!descriptors) {
			scan.addHidden(pid);
			continue;
		}
		for(const std::string& fd : *descriptors) scan.add(pid, fd, folder + "/" + fd);
		read += static_cast<long long>(descriptors->size());
		scan.add(pid, WORKING_FOLDER, procTable::pathOf(pid, WORKING_FOLDER));
	}
	return scan;
}

void openFiles::addHidden(long long pid) {
	const std::optional<long long> user = procTable::uidOf(pid);
	// One that has ended meanwhile hides nothing.
	if(!user) return;
	if(*user == static_cast<long long>(::geteuid())) {
		hiddenOfOwn++;
	} else {
		hiddenOfOthers++;
	}
}

// Only paths: sockets, pipes and anonymous inodes read as socket:[123] and have no file to ask about.
void openFiles::add(long long pid, const std::string& fd, const std::string& link) {
	const std::string target = files::linkTarget(link).value_or("");
	if(!text::startsWith(target, "/")) return;
	openHandle handle;
	handle.pid = pid;
	handle.fd = fd;
	handle.target = target;
	handles.push_back(handle);
}

std::string openFiles::hiddenText() const {
	Strings groups;
	if(hiddenOfOthers > 0) {
		groups.push_back(procTable::counted(static_cast<std::size_t>(hiddenOfOthers)) + " of other users");
	}
	if(hiddenOfOwn > 0) {
		groups.push_back(quantity::of(hiddenOfOwn, "protected process", "protected processes") + " of this user");
	}
	return text::join(" and ", groups) + " could not be read" + toolMentions::advice("; as root ft ps sees them");
}

std::string openFiles::hiddenWords() const {
	if(hidden() == 0) return "";
	return "; " + hiddenText();
}

std::vector<openHandle> openFiles::on(const pathScope& scope) const {
	std::vector<openHandle> found;
	for(const openHandle& handle : handles) {
		if(!scope.covers(handle.target)) continue;
		found.push_back(handle);
		found.back().mode = WORKING_FOLDER;
		if(handle.fd != WORKING_FOLDER) found.back().mode = descriptorMode(handle.pid, handle.fd);
	}
	return found;
}

std::vector<openHandle> openFiles::deleted(const pathScope& scope) const {
	const std::string mark = DELETED;
	std::vector<openHandle> found;
	for(const openHandle& handle : handles) {
		if(handle.fd == WORKING_FOLDER || !text::endsWith(handle.target, mark)) continue;
		const std::string original = handle.target.substr(0, handle.target.size() - mark.size());
		if(regex::matches(MEMORY_BACKED, original) || !scope.covers(original)) continue;
		const std::optional<struct stat> status = files::status(procTable::pathOf(handle.pid, "fd/" + handle.fd));
		// One with another name left keeps its space when its holder ends.
		if(!status || status->st_nlink > 0) continue;
		found.push_back(handle);
		found.back().original = original;
		found.back().bytes = spaceOf(*status);
		found.back().inode = std::to_string(status->st_dev) + ":" + std::to_string(status->st_ino);
	}
	return found;
}

long long openFiles::keptBytes(const std::vector<openHandle>& deletedHandles) {
	std::map<std::string, long long> bytesByInode;
	for(const openHandle& handle : deletedHandles) bytesByInode[handle.inode] = handle.bytes;
	long long kept = 0;
	for(const auto& [inode, bytes] : bytesByInode) kept += bytes;
	return kept;
}

std::string openFiles::descriptorMode(long long pid, const std::string& fd) {
	const std::optional<std::string> info = procTable::content(pid, "fdinfo/" + fd);
	if(!info) return "?";
	const std::optional<regex::match> found = regex::first(OPEN_FLAGS, *info);
	if(!found) return "?";
	const unsigned long flags = std::strtoul((*found)[1].c_str(), nullptr, 8);
	const Strings access = {"r", "w", "rw", "?"};
	const std::string& mode = access[flags & 3];
	if((flags & APPEND) == 0) return mode;
	if(mode == "w") return "append";
	return mode + " append";
}

std::vector<fileLock> fileLocks::on(const Strings& paths) {
	std::unordered_map<std::string, std::string> pathByInode;
	for(const std::string& path : paths) {
		const std::optional<struct stat> status = files::status(path);
		if(status) pathByInode[deviceNumber::text(status->st_dev) + ":" + std::to_string(status->st_ino)] = path;
	}
	std::vector<fileLock> locks;
	for(const std::string& line : text::split("\n", files::read("/proc/locks").value_or(""))) {
		const std::optional<regex::match> found = regex::first(LOCK_LINE, line);
		if(!found) continue;
		const auto locked = pathByInode.find((*found)[5]);
		if(locked == pathByInode.end()) continue;
		locks.push_back({!(*found)[1].empty(), (*found)[2], text::lower((*found)[3]),
			text::toInteger((*found)[4]), locked->second});
	}
	return locks;
}

std::string fileLocks::brief(const fileLock& lock) {
	if(lock.waiting) return holderOf(lock) + " waits for a " + lock.access + " lock";
	return holderOf(lock) + " holds a " + lock.access + " lock";
}

std::string fileLocks::text(const fileLock& lock) {
	std::string verb = " holds";
	if(lock.waiting) verb = " waits for";
	return holderOf(lock) + verb + " a " + lock.kind + " " + lock.access + " lock on " + shownPath::of(lock.path);
}
