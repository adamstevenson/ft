#pragma once
#include "text.h"

#include <string>

// Lists of name globs as a caller writes them.
class nameGlobs {
public:
	// The globs of a comma-separated list, each brace list expanded: "*.{jpg,png},*.gif" is three globs.
	static Strings parse(const std::string& spec);
	// The entries of a comma-separated list as given, each brace list kept whole.
	static Strings entries(const std::string& spec);
	// The entries of a list that picks files, split at a comma or a |, each brace list kept whole. Models join
	// file globs with a | (*.jpg|*.png) as often as with a comma, and a | in a file name is rare enough to give up.
	static Strings fileEntries(const std::string& spec);
	// One glob with its brace lists expanded as the shell expands them: *.{jpg,png} is *.jpg and *.png,
	// {a,b}.{x,y} four globs. fnmatch() and glob() read a brace as itself. Refuses lists that name too many globs.
	static Strings expanded(const std::string& glob);
	// The same for anyPathMatch, which cannot match a glob of any number of wildcards: refuses one with too many.
	static Strings expandedForPaths(const std::string& glob);
	static bool hasBraceList(const std::string& glob);

	// flags are fnmatch's.
	static bool anyMatch(const std::string& name, const Strings& globs, int flags = 0);
	// A path matched as the shell matches one: * and ? stay inside one folder name, and a ** between two slashes stands
	// for any number of folders, none included. At the end it takes all below the folder before it.
	static bool anyPathMatch(const std::string& path, const Strings& globs);
};
