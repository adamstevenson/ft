#pragma once
#include "pathScope.h"
#include "procTable.h"

#include <optional>
#include <string>

// The processes a report on open files is about: every one, or those pid and pattern pick.
struct askedHolders {
	std::optional<long long> pid;
	// Those the pattern picked; nothing when none was given.
	std::optional<Pids> matching;
	// " with pid 812 matching worker", '' for every process.
	std::string words;

	bool cover(long long holder) const;
};

// Who holds some paths open, from one scan of /proc where lsof and fuser are not installed: ft ps --holding.
class fileHoldersReport {
public:
	// The exit code.
	static int print(const pathScope& scope, const askedHolders& asked);
};

// Deleted files still held open, and the disk space each keeps until its holders close it: ft ps --deleted.
class deletedFilesReport {
public:
	// The exit code.
	static int print(const pathScope& scope, const askedHolders& asked);
};
