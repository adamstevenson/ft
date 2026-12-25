#pragma once
#include <string>

// How a path is printed: relative to the folder the caller works in when ftmcp names one, else as it is. A line break
// in a name is written \n, so that each path stays on one line and no name can look like a row of its own.
class shownPath {
public:
	static void relativeTo(const std::string& folder);
	// The caller's base under ftmcp, '' on the CLI and for the root, under which no path is shorter.
	static const std::string& base();
	static bool isBaseRoot();
	static std::string of(const std::string& path);
	// The same with a line break as it is, for the data of a row and for a path to be given back.
	static std::string whole(const std::string& path);
	// The whole path relative to a folder of the caller's own, '' for none.
	static std::string from(const std::string& folder, const std::string& path);
	// The path as shown, with a trailing slash when it is a folder, so a listing tells them apart.
	static std::string marked(const std::string& path);
	// The same for a name that is no path, as that of an archive's member.
	static std::string onOneLine(const std::string& shown);
};
