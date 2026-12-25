#pragma once
#include <string>
#include <sys/stat.h>

// What a path is, in words, and the mode chmod sets on it.
class pathKind {
public:
	// The permissions with setuid, setgid and sticky: a mode less the bits that say what the path is.
	static constexpr mode_t MODE_BITS = 07777;
	static mode_t modeOf(const struct stat& status) { return status.st_mode & MODE_BITS; }

	static bool isFile(const struct stat& status) { return S_ISREG(status.st_mode); }
	static bool isFolder(const struct stat& status) { return S_ISDIR(status.st_mode); }
	static bool isLink(const struct stat& status) { return S_ISLNK(status.st_mode); }

	// "file", "folder", "symlink", "socket", "block device" ...
	static std::string word(const struct stat& status);
	// "a file of 600 bytes", "a folder".
	static std::string phrase(const struct stat& status);
	// What a path leads to, following symlinks; 'nothing' when nothing is there.
	static std::string of(const std::string& path);
};
