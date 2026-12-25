#pragma once
#include "argParser.h"

#include <string>
#include <string_view>

// What every edit checks before it writes, and what it says when it finds nothing to change.
class editGuards {
public:
	// Refuses content that would not parse before it is written, unless --allow-invalid was given: a tool that breaks
	// itself in the middle of a change cannot make the next edit. The refusal calls it by the name given.
	static void requireParses(const std::string& path, std::string_view content,
		const std::string& name, const flagValues& flags);
	// The same for the result of an edit that waits in another file. One over the size limit is not checked.
	static void requireResultParses(const std::string& path, const std::string& resultPath, const flagValues& flags);
	// A rename over a read-only file succeeds whenever its folder is writable, so the file's own permissions are
	// checked here.
	static void requireWritable(const std::string& path);
	// Why a search text is not in the files; whitespace and line endings are invisible to the caller.
	static std::string diagnoseMiss(const Strings& paths, const std::string& search);
	// Where the matches are, so a wrong --expect is fixed in one more call.
	static std::string matchSites(const Strings& paths, const std::string& search);
};
