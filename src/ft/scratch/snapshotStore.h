#pragma once
#include "orderedMap.h"
#include "text.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

class caseMisses;

// How a snapshotted file stands now. deleted: no regular file is at its path, though a symlink may be. touched: same
// bytes and mode, another mtime, so rewritten with what it held. unread: of the size saved, but its bytes cannot be
// read.
enum class fileState { same, changed, deleted, mode, touched, unread };

// One file as a snapshot holds it.
struct snapshotFile {
	std::string path;
	long long size = 0;
	std::string sha256;
	long long mode = 0;
	// Not recorded by the oldest snapshots.
	std::optional<long long> modified;

	// The folder above it that has become a symlink since it was saved, or ''. What the path reaches is another file
	// then.
	std::string linkAbove() const;
	// What a state but unread was judged on: " (size changed, 4B -> 12B)", " (same size, content differs)", " (mode
	// 644 -> 755, content same)", " (mtime only, content same)"; for a deletion what has taken its place, '' for
	// nothing.
	std::string detail(fileState state) const;

	// Whether restore writes the file back: its bytes or its mode differ, it is gone, or it cannot be compared.
	static bool isAltered(fileState state) { return state != fileState::same && state != fileState::touched; }
};

struct savedSnapshot {
	std::string id;
	std::string label;
	long long created = 0;
	// Of that second, so snapshots made in one second keep their order; 0 for those from before it was recorded.
	long long microsecond = 0;
	// The folders whose files were saved whole.
	Strings folders;
	// Every folder above a file => its mode, for one that has to be made again. Not recorded by the oldest snapshots.
	orderedMap<std::string, long long> folderModes;
	std::vector<snapshotFile> files;
	// Where the snapshot itself is.
	std::string folder;

	std::string blob(const snapshotFile& file) const { return folder + "/blobs/" + file.sha256; }
	long long bytes() const;
};

// Copies of files set aside before a risky change. Each snapshot is a folder under $XDG_STATE_HOME/ft/snapshots
// (~/.local/state by default) holding manifest.json, with each file's path, size, sha256 and mode, and the bytes
// themselves, kept once per distinct content. A save that a signal ends leaves its folder without a manifest; a later
// save removes it.
class snapshotStore {
public:
	// What the paths of a call name: the regular files, and apart from them the symlinks, since restoring one as a
	// file would replace the link; and the folders given.
	struct namedPaths {
		Strings files;
		Strings links;
		Strings folders;
		// Those of the files that a walk of the folders found, not the call named.
		std::set<std::string> walked;
	};

	struct saving {
		savedSnapshot snapshot;
		// Files a walk found that were gone before they could be copied.
		Strings vanished;
	};

	static std::string root();
	// Newest first.
	static std::vector<savedSnapshot> all();
	// Those of files under the folder the caller works in, in the same order: another folder's snapshots are never what
	// a bare list, diff or restore means.
	static std::vector<savedSnapshot> underBase(std::vector<savedSnapshot> snapshots);
	// The snapshot with this id or id prefix, among all; '' is the newest of those underBase() keeps.
	static savedSnapshot find(const std::string& id);
	// A file itself, the files under a folder (less folders named .git), the files a glob matches.
	static namedPaths pathsNamedBy(const Strings& given, caseMisses& misses);
	// Files under the snapshot's saved folders that it does not hold: made since it was saved. A snapshot saved
	// before folders were recorded names none.
	static Strings added(const savedSnapshot& snapshot);
	static saving save(const namedPaths& found, const std::string& label);

private:
	// Copies the files into the snapshot's folder and lists them in its manifest.
	static void fill(saving& outcome, const namedPaths& found);
};
