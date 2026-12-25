#pragma once
#include "currentFiles.h"
#include "orderedMap.h"

#include <string>

// ft snapshot restore: writes back the files that differ from the snapshot, and reports each.
class snapshotRestoration {
public:
	snapshotRestoration(const savedSnapshot& snapshot, const std::vector<snapshotFile>& files);

	// The exit code.
	int run();

private:
	const savedSnapshot& snapshot;
	judgedFiles outcomes;
	Strings restored;
	// The folders made again, each after those above it.
	Strings madeFolders;
	// Those of them left at mode 700.
	Strings privateFolders;
	// Each file that had other names (hard links) => how many. Writing back puts a new file at the one name.
	orderedMap<std::string, long long> otherNames;
	// Each path at which something else stood than a file => "symlink to /etc/hostname", "named pipe".
	orderedMap<std::string, std::string> replaced;
	// One for each file that has another owner than the one it replaced.
	Strings ownerNotes;

	void writeBackAltered();
	void writeBack(const snapshotFile& file);
	void makeFolder(const std::string& folder);
	void giveFolderModes();
	// Says how far a restore came that could not write back one of the altered files.
	[[noreturn]] void failStopped(const std::string& problem) const;
	void show(const judgedFile& outcome) const;
	std::string reasonFor(const judgedFile& outcome) const;
};
