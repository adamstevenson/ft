#pragma once
#include "snapshotStore.h"

#include <string>
#include <sys/stat.h>
#include <unordered_map>
#include <vector>

struct judgedFile {
	snapshotFile file;
	fileState state;
	// Why an unread one cannot be read, else ''.
	std::string problem;

	// What the state was judged on.
	std::string detail() const;
};
using judgedFiles = std::vector<judgedFile>;

// What stands now at the paths some snapshots saved. A file is read once however many of the snapshots hold it, and not
// at all when its size alone tells that it changed.
class currentFiles {
public:
	explicit currentFiles(const std::vector<snapshotFile>& saved);

	judgedFiles judged(const std::vector<snapshotFile>& files) const;
	// The files known to differ in what restore puts back.
	static long long alteredCount(const judgedFiles& outcomes);
	static long long unreadCount(const judgedFiles& outcomes);

private:
	struct presentFile {
		struct stat status;
		// '' for one that was not read, or could not be.
		std::string sha256;
		std::string problem;
	};

	// The regular files at the paths, none where a folder above has since become a link to another place.
	std::unordered_map<std::string, presentFile> present;

	void readContents(const Strings& paths);
	judgedFile judged(const snapshotFile& file) const;
	static fileState stateOf(const snapshotFile& file, const presentFile& now);
};
