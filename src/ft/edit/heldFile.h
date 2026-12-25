#pragma once
#include "openDescriptor.h"

#include <optional>
#include <string>
#include <sys/stat.h>

// A file from before an edit reads it until its new content is in its place. Another edit by ft waits for that and then
// works on the result, as else the later of the two would put back what the first one changed. Programs that ask for no
// lock are not kept out, so the edit looks once more before it writes.
class heldFile {
public:
	// To be made before the file is read. A file that cannot be locked, or not soon, is edited all the same.
	explicit heldFile(const std::string& path);

	// Refuses when another program has changed the file since.
	void requireUnchanged() const;

private:
	std::string path;
	std::optional<openDescriptor> file;
	std::optional<struct stat> found;

	void lock();
	bool isReplaced() const;
};
