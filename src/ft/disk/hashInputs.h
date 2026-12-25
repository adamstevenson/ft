#pragma once
#include "caseMisses.h"
#include "fileSelection.h"
#include "linkChain.h"
#include "orderedMap.h"

#include <limits>
#include <string>
#include <vector>

struct hashInput {
	std::string path;
	// A followed link; the rest is of the file it leads to.
	bool isLink = false;
	long long size = 0;
	dev_t device = 0;
	ino_t inode = 0;
};

// What ft hash reads from the paths given: files as given, the files a glob matches and every file
// under a folder. A symlink, given or found, is hashed only when following was asked for and it leads
// to a file; any other is kept apart, as is a pipe, socket or device, to be named rather than silently
// skipped or followed.
class hashInputs {
public:
	hashInputs(bool follow, fileSelection& selection) : follow(follow), selection(selection) {}

	// A folder given is walked; any other path is taken as it is. Each path, given or found, is kept only
	// when the selection accepts it.
	void gather(const Strings& given);
	// Ends a walk once it has gathered more files than this, for a caller that needs no exact count.
	void stopPast(std::size_t files) { most = files; }

	const std::vector<hashInput>& files() const { return found; }
	// Paths given that lead to nothing, each with the reason, reported in a row of its own.
	const orderedMap<std::string, std::string>& missing() const { return absent; }
	// Each link not hashed, with where it leads.
	const orderedMap<std::string, linkChain>& links() const { return unhashedLinks; }
	bool follows() const { return follow; }
	// The pipes, sockets and devices met: "/dev/null (character device), pp (named pipe)", '' for none.
	std::string otherKindsText() const;
	// "3 links: a, b (broken), c (loop); follow=true hashes the files they lead to"; once following,
	// "2 links that lead to no file: ...".
	std::string linksText() const;

	// The case notes, after a verdict: on the files the name globs and the path globs passed over by case.
	void writeCaseNotes() const;
	// The same words as clauses, for a noResult.
	std::string caseClauses() const;

private:
	bool follow;
	fileSelection& selection;
	std::vector<hashInput> found;
	orderedMap<std::string, std::string> absent;
	orderedMap<std::string, linkChain> unhashedLinks;
	// Path => "named pipe".
	orderedMap<std::string, std::string> otherKinds;
	std::size_t most = std::numeric_limits<std::size_t>::max();
	// The files a glob given passed over only for their letter case.
	caseMisses globCaseMisses;

	void addSelected(const walkedEntry& entry);
	void addFile(const std::string& path, bool isLink, const struct stat& status);
	void dropRepeats();
};
