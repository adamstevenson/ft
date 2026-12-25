#pragma once
#include "byteStream.h"
#include "levelTally.h"
#include "text.h"

#include <memory>
#include <string>
#include <string_view>

// A log file read in complete lines: an unfinished last line is left for the next read. A read that fails is refused
// with the reason, since a cursor moved past it would lose the lines it missed.
class logReader {
public:
	struct scan {
		Strings lines;
		// How many lines there were, and how many of them the pattern kept.
		long long total = 0;
		long long matched = 0;
		// How many PCRE gave up on.
		long long unchecked = 0;
		// How much of the end of the file was read, when that is not all that was asked for; else 0.
		long long onlyLastBytes = 0;
		// The levels of the lines kept.
		levelTally tally;
	};

	// A delimited pattern, '' for every line. A compressed or wide-encoded log is read as the text it holds; the inode
	// is the file's own, so a rotation is still seen.
	logReader(const std::string& path, const std::string& pattern);

	long long size() const { return byteCount; }
	long long inode() const { return fileInode; }
	// Just past the last complete line: where the next read starts.
	long long end() const { return completeEnd; }
	// The last bytes before an offset, which tell whether a file still holds what was read of it.
	std::string endBefore(long long offset);

	scan lastLines(long long count);
	// The complete lines from an offset on, the last keep of those that match the pattern.
	scan linesFrom(long long start, long long keep);

private:
	std::string path;
	std::unique_ptr<byteStream> stream;
	std::string pattern;
	// Whether the first line of the entry being read matched.
	bool entryMatched = false;
	long long byteCount = 0;
	long long fileInode = 0;
	long long completeEnd = 0;

	void moveTo(long long offset);
	void requireSound() const;
	[[noreturn]] void failToRead() const;
	std::string readAt(long long offset, long long length);
	long long numberAt(long long offset);
	long long startOfLast(long long count);
	long long lineStartFrom(long long offset);
	bool keeps(std::string_view line, scan& read);
};
