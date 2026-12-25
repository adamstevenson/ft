#pragma once
#include <string>

// A read with no range of a large file prints only its head, with a note on the tool that reads all of it. A data file
// is large sooner than one whose lines are read as they stand.
class dataPreview {
public:
	static constexpr long long HEAD_LINES = 20;
	static constexpr long long LINE_CLIP = 300;
	// A line of more bytes is cut to LINE_CLIP in a read of any lines.
	static constexpr long long LONGEST_LINE = 262144;

	static bool applies(const std::string& path, long long size);
	// "this CSV file is 3.1MB, over the 256KB ...": what was cut, why, and where the rest is.
	static std::string note(const std::string& path, long long size, long long shownLines, long long width);
	// "2 lines over 256KB are cut to their first 300 bytes; ...": how to read the rest of them.
	static std::string cutLinesNote(long long cutLines);
	// "CSV", "TSV", "JSON" or "JSONL" by the file's extension, '' for any other file.
	static std::string kind(const std::string& path);
};

// A data file read whole and long enough that a count or a total taken from its lines goes wrong: the note names
// the tool that counts it in one call, in the file's own keys or columns.
class countByEye {
public:
	static std::string note(const std::string& path, const std::string& content, long long lineCount);
};
