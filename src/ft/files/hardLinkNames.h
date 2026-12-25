#pragma once
#include "text.h"

#include <map>
#include <string>
#include <sys/stat.h>
#include <utility>

// The other names of the hard-linked files among some paths, for ft stat. The kernel keeps only a count, so they are
// found by walking the caller's folder (or a file's own, when the file lies outside it) on the file's
// filesystem, for an inode equal to the file's. Each folder is walked once for all the paths. The walk is bounded, and
// the answer says where it looked when it found fewer names than the count.
class hardLinkNames {
public:
	explicit hardLinkNames(const Strings& paths);
	// "here/x, here/y: all 2 names, this one included, sorted (found under /srv)", or "here/y (1 of the other 2 found
	// under /srv; the rest lie outside it)", names as ls and find print them: relative to the base.
	std::string text(const std::string& path, const struct stat& status) const;

private:
	using fileId = std::pair<dev_t, ino_t>;

	// What a walk of one folder looks for, and what it met.
	struct search {
		std::map<fileId, Strings> names;
		// "under /srv", or "in the first 50,000 entries under /srv".
		std::string where;
	};

	// By the folder walked.
	std::map<std::string, search> searches;

	static void walk(const std::string& root, search& wanted);
};
