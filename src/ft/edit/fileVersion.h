#pragma once
#include <optional>
#include <string>
#include <sys/stat.h>

// What a path holds at one time, told from what it holds later by its inode, size and time of change. An edit takes it
// before it reads the file, and does not put its result in the place of what another program wrote since.
class fileVersion {
public:
	static fileVersion of(const std::string& path);
	bool isCurrent() const;

private:
	explicit fileVersion(const std::string& path);

	std::string path;
	// Nothing when no file is there.
	std::optional<struct stat> status;
};
