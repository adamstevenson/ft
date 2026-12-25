#pragma once
#include "descent.h"
#include "files.h"
#include "text.h"

#include <functional>
#include <optional>
#include <string>
#include <sys/stat.h>

class excludeList;

// One path met by a walk, or given by itself. Its kind comes with the folder's own listing; the rest of
// its status is read the first time it is asked for, so a walk that needs names alone reads names alone.
class walkedEntry {
public:
	// The path must live as long as the entry, which refers to it.
	explicit walkedEntry(const std::string& path);
	// kindBits are the S_IFMT bits of its mode, 0 when they are not known yet.
	walkedEntry(const std::string& path, mode_t kindBits);
	// With the status it is to be judged by, such as that of the file a link leads to.
	walkedEntry(const std::string& path, const struct stat& status) : place(path), known(status), isRead(true) {}

	// In a walk it holds until the visit returns.
	const std::string& path() const { return place; }
	bool isFile() const { return S_ISREG(known.st_mode); }
	bool isFolder() const { return S_ISDIR(known.st_mode); }
	bool isLink() const { return S_ISLNK(known.st_mode); }
	// By S_IFMT bits.
	bool isOfKind(mode_t bits) const { return (known.st_mode & S_IFMT) == bits; }
	// lstat() of the path; nothing but its kind once the path is gone.
	const struct stat& status() const;
	// False for a path deleted since its folder was read.
	bool isThere() const;

private:
	const std::string& place;
	mutable struct stat known = {};
	mutable bool isRead = false;
	mutable bool isGone = false;
};

// Every entry under a folder, depth first in name order, never following a symlink: what du, find,
// chmod, link and hash walk. A folder named in skipped is passed over and remembered, as are a
// folder that cannot be read and a mount of another filesystem, so the caller can say what it did
// not see.
class treeWalk {
public:
	using visitor = std::function<void(const walkedEntry& entry)>;

	explicit treeWalk(const Strings& skipped) : skipped(skipped) {}

	// Names and paths the caller asked to pass over, a folder so excluded not entered; unlike the skipped
	// folders, passed over without a note, though an entry that matched nothing is named
	// (fileSelection::unmatchedWords()). The list must outlive the walk.
	void exclude(excludeList& list) { excluded = &list; }
	// The levels below a folder the walk goes, find -maxdepth: 1 visits only the folder's own entries.
	void limitDepth(long long levels) { deepest = levels; }
	// Stay on the filesystem the folder is on, as du -x does: another mount under it is not its space.
	void stayOnFilesystemOf(const std::string& folder);

	// Visits each entry under the folder, the folder itself left out.
	void entries(const std::string& folder, const visitor& visit);
	// Called from a visit: the walk under way ends after it.
	void stop() { isStopped = true; }

	// The notes that say what a walk did not see; howToInclude tells the reader how to see the skipped.
	void notes(const std::string& howToInclude) const;
	// What the walk did not see, as "; "-joined words for a sentence, '' when it saw everything.
	std::string unseenWords(const std::string& howToInclude) const;
	const Strings& unreadable() const { return unreadableFolders; }

private:
	// Each folder as the length of its path.
	using openFolders = descent<std::size_t, files::entry>;

	Strings skipped;
	excludeList* excluded = nullptr;
	bool staysOnDevice = false;
	dev_t device = 0;
	std::optional<long long> deepest;
	bool isStopped = false;
	Strings passedOver;
	Strings unreadableFolders;
	Strings otherFilesystems;

	void enter(const std::string& path, openFolders& way);
	bool isEntered(const walkedEntry& folder, const std::string& name);
	Strings unseen(const std::string& howToInclude) const;
	std::string passedOverWords() const;
};

