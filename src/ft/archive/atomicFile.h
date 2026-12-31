#pragma once
#include "byteStream.h"
#include "freePlace.h"
#include "shownPath.h"

#include <string>
#include <string_view>
#include <sys/types.h>

// Where a file goes, and what a message calls it, which is its path unless said otherwise.
struct filePlace {
	filePlace(const std::string& path) : filePlace(path, path) {}
	filePlace(const std::string& path, const std::string& name) : path(path), name(name) {}

	std::string shown() const { return shownPath::onOneLine(name); }

	std::string path;
	std::string name;
};

// A file replaced in one step: the new bytes go to a temp file beside it, which is renamed over it, so no reader
// sees half a file and a failure leaves the old one whole. The new file has the mode given, and the owner, the group
// and the access control list of the one it replaces. Each answers the note there is on that:
// replacedFile::ownerNote(). With standingFile::refused nothing is replaced: a file that is there by then stays, and the
// call fails.
class atomicFile {
public:
	static std::string write(const filePlace& place, std::string_view content, mode_t mode);
	static std::string copy(const std::string& source, const filePlace& place, mode_t mode,
		standingFile standing = standingFile::replaced);
	static std::string fromStream(const filePlace& place, byteStream& content, mode_t mode,
		standingFile standing = standingFile::replaced);
	// A symlink put in place the same way.
	static void link(const std::string& leadingTo, const filePlace& place, standingFile standing);
};
