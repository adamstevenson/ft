#pragma once
#include "pathScope.h"
#include "text.h"

#include <limits>
#include <string>
#include <vector>

// A path some process holds open.
struct openHandle {
	long long pid = 0;
	// The descriptor's number, or "cwd" for a working folder.
	std::string fd;
	std::string target;
	// r, w, rw, append, "rw append", cwd or ?; filled in by openFiles::on().
	std::string mode;
	// These three are filled in by openFiles::deleted(): the path it had, and the space it still takes.
	std::string original;
	long long bytes = 0;
	std::string inode;
};

// Every open file descriptor of every other process, from /proc/<pid>/fd, and each process's working
// directory: who holds what, where lsof and fuser are not installed. A process of another user, or one of this user
// that is protected (not dumpable), hides its descriptors unless ft runs as root; those processes are counted, not
// guessed at.
class openFiles {
public:
	static constexpr const char* DELETED = " (deleted)";

	// Every process, or with a limit, processes until that many descriptors have been read: ft stat looks
	// on every call and must stay cheap on a box with a great many open files.
	static openFiles scan(long long descriptorLimit = std::numeric_limits<long long>::max());

	long long hidden() const { return hiddenOfOthers + hiddenOfOwn; }
	// "3 processes of other users and 1 protected process of this user could not be read; as root ft ps sees them"
	std::string hiddenText() const;
	// The same as words to end a sentence, or '' when every process could be read.
	std::string hiddenWords() const;

	// The handles on paths the scope covers, each with its mode.
	std::vector<openHandle> on(const pathScope& scope) const;
	// Handles on files whose every name was deleted since they were opened: the original path, and the bytes the
	// file still holds on disk until its last holder closes it.
	std::vector<openHandle> deleted(const pathScope& scope) const;

	// The disk space deleted handles keep, each file once however many descriptors hold it.
	static long long keptBytes(const std::vector<openHandle>& deletedHandles);
	// r, w or rw from the access bits of the descriptor's open flags (/proc/PID/fdinfo/N); a write-only
	// descriptor opened with O_APPEND is "append", a read-write one "rw append"; ? when unreadable.
	static std::string descriptorMode(long long pid, const std::string& fd);

private:
	std::vector<openHandle> handles;
	long long hiddenOfOthers = 0;
	long long hiddenOfOwn = 0;

	// Counts a process that could not be read.
	void addHidden(long long pid);
	// Where the link leads, when that is a path.
	void add(long long pid, const std::string& fd, const std::string& link);
};

struct fileLock {
	bool waiting = false;
	// FLOCK, POSIX or OFDLCK.
	std::string kind;
	// read or write.
	std::string access;
	long long pid = 0;
	std::string path;
};

// The locks /proc/locks lists on some files, matched by device and inode the way the kernel prints them.
class fileLocks {
public:
	static std::vector<fileLock> on(const Strings& paths);
	// "pid 812 holds a write lock": short, for a sentence.
	static std::string brief(const fileLock& lock);
	// "pid 812 holds a FLOCK write lock on app.log"
	static std::string text(const fileLock& lock);
};
