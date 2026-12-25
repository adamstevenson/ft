#pragma once
#include <map>
#include <string>
#include <sys/stat.h>
#include <utility>

// The files a listing met, counted once each: a file with several names (hard links) is one file, and
// its bytes count once, as du counts them.
class distinctFiles {
public:
	void add(const struct stat& status);
	long long bytes() const { return byteCount; }
	bool sharesNames() const { return names != distinct; }
	// "12 files", or "24 regular files (25 names: 1 file has 2 names)" when some are names of one file.
	std::string label() const;
	// The files said plainly as regular files, for a listing that also holds links: "24 regular files", with
	// the names they go by when some have several. Measured: "25 names, 24 distinct files, 1 link" was
	// read as 25 files.
	std::string regularLabel() const;

private:
	long long names = 0;
	long long distinct = 0;
	long long byteCount = 0;
	// Device and inode => the names of it met, for the files with more than one name.
	std::map<std::pair<dev_t, ino_t>, long long> seen;
};
