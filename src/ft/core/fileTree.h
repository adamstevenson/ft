#pragma once
#include "text.h"

#include <string>

// Paths as places in the folder tree, symlinks taken as the links they are.
class fileTree {
public:
	// Anything at the path, a broken symlink included.
	static bool occupied(const std::string& path);
	// A real folder: a symlink to one is moved or copied as the link it is.
	static bool isFolder(const std::string& path);
	// Where a path sits with its folder resolved and its own name kept, so two spellings of one place compare
	// equal without following a symlink at the end. A path that does not exist yet, or that goes
	// through a broken symlink, is placed under its nearest folder that does.
	static std::string located(const std::string& path);
	// The path itself, or its nearest ancestor that is not too long for the system to have.
	static std::string shortEnough(const std::string& path);
	// The path itself when it exists, else its nearest ancestor that does.
	static std::string nearestExisting(std::string path);
	// Refuses a path longer than the system takes, or with a name in it that is. Making it folder by folder would stop
	// halfway.
	static void requireCreatableLength(const std::string& path);
	// Whether a rename can take the path into the folder. Two mounts of one filesystem have the same device, and yet
	// the system refuses a rename from one to the other.
	static bool sameMount(const std::string& path, const std::string& folder);
	// A folder's entry names, less . and ..
	static Strings entries(const std::string& folder);
	// Deletes what a move across filesystems has already copied.
	static void removeOriginal(const std::string& path);
	// Deletes a file, a symlink (removed, never followed) or a whole folder: '' when it is gone, else the reason
	// it is not.
	static std::string removeTree(const std::string& path);
};
