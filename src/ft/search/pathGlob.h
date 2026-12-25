#pragma once
#include "caseMisses.h"
#include "text.h"

#include <string>

// Paths given as globs, expanded here since the MCP face hands them over with no shell.
class pathGlob {
public:
	static bool isPattern(const std::string& path);
	// A brace list expands as the shell expands it: media/*.{jpg,png} is media/*.jpg and media/*.png.
	static Strings expand(const std::string& pattern);
	// expand(), keeping in misses the files the pattern passed over only for their letter case, or because its brackets
	// are part of another file's name. A pattern that matches nothing is refused, naming the files it matches in another
	// case.
	static Strings expandNoting(const std::string& pattern, caseMisses& misses);
	// The paths the pattern matches once the case of its last name is ignored, less those it found: raw/*.cr2
	// passes over raw/B.CR2. The folders before the last name are matched as given, as a dot file is not.
	static Strings passedOverByCase(const std::string& pattern, const Strings& found);
	// files=["raw/*.[cC][rR]2"]: the argument that selects what the patterns of misses passed over; '' for none.
	static std::string caseSelector(const caseMisses& misses);
};

// A folder and every folder below it, for a ** glob segment: names starting with a dot and linked folders are left
// out, as glob() leaves out dot names and a walk does not follow links; '' stands for the current folder. Past
// MOST_FOLDERS the search for them stops, and the answer then says so.
class globstarFolders {
public:
	static constexpr std::size_t MOST_FOLDERS = 20000;

	// Adds the folders that cannot be read to closed.
	static Strings below(const std::string& base, Strings& closed);
};
