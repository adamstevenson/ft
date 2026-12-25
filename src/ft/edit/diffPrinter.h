#pragma once
#include <string>

class diffPrinter {
public:
	// The unified diff between two files on disk, labelled as the old and new one of path; '' with a note when it
	// cannot be made, as the edit it shows is sound without it.
	static std::string diff(const std::string& path, const std::string& oldPath, const std::string& newPath);
	// The diff with each added and context line's number in the new file, so the next edit or its @line hint can be
	// written from it without reading the file again.
	static std::string withNewLineNumbers(const std::string& diff);
};
