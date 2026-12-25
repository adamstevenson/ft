#pragma once
#include "lineQuery.h"
#include "text.h"

#include <string>
#include <vector>

// Older rotations of a log named in a file list but left out of it. Measured: six runs searched app.log
// and app.log.1 alone; the earliest lock timeout was in app.log.3.gz and the upstream switch in app.log.2.gz.
class rotatedSiblings {
public:
	// The rotations of each log in named that searched leaves out, one rotatedSiblings per log. A log's
	// numbered siblings count as its rotations only beside the log itself or a compressed one, so
	// chapter.1 beside chapter.2 is no rotation.
	static std::vector<rotatedSiblings> leftOut(const Strings& named, const Strings& searched);
	// The words of each rotation a search left out that holds lines it would have counted: tool names the
	// search, query is what it ran and found how many lines it found itself.
	static Strings searchWordsFor(const Strings& named, const Strings& searched, const std::string& tool,
		const lineQuery& query, long long found = 0);
	// The lines of the paths that the query counts, less blank ones. The caller did not name these files, so one that
	// cannot be read is passed over, and one that is damaged is read up to there.
	static long long matchingLines(const Strings& paths, const lineQuery& query);

	// "oldest first: app.log.1, app.log; the earliest ERROR in these 2 files is logs/app.log.1:5 at
	// 2026-12-01T03:23:39Z", for a log and the rotations of it among the other files read; '' without any, when some are
	// numbered and some dated, or without an ERROR entry. Measured: a run that read both reported the first ERROR of
	// the newer file, shown first.
	static std::string earliestErrorWords(const std::string& log, const Strings& alsoRead);

	// "logs/gateway/ also holds app.log.2.gz, app.log.3.gz, older rotations of app.log not searched (7 more
	// matching lines, 12 with the 5 found here); ft_grep reads .gz, so name them or pass logs/gateway/app.log*".
	// The sum is given because runs added the two counts by hand and wrote 11 for 12, twice.
	std::string searchWords(const std::string& tool, long long matching, long long found = 0) const;
	// The same for a read, which only names them.
	std::string shownWords() const;

private:
	// The log's folder as the caller named it.
	std::string folder;
	std::string stem;
	Strings paths;

	rotatedSiblings(const std::string& folder, const std::string& stem, const Strings& paths)
		: folder(folder), stem(stem), paths(paths) {}
	std::string heldWords() const;
	std::string glob() const;
	// ".gz" of the first that is compressed, '' when none is.
	std::string compressedSuffix() const;
};
