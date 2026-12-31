#pragma once
#include "json.h"
#include "mcpTool.h"
#include "text.h"

#include <string>

// Which calls of a session have to wait for which, though they run side by side: a call sees what the calls sent
// before it write to the paths it names, and nothing that those sent after it write. What a program writes nobody can
// know, so no read waits for one; a write does, as the program may be reading what it changes.
class callOrder {
public:
	// What a call touches, as far as its arguments tell. Real paths; a folder stands for all below it.
	struct reach {
		// Those written among them.
		Strings named;
		Strings written;
		// A program may read any file, and a pipe may run one.
		bool mayRunPrograms = false;
		// It waits for something to happen to what it names, which a later call may be about to do.
		bool isWatching = false;
		// What it writes may be symlinks, or folders that hold some.
		bool mayMakeLinks = false;
	};

	// defaultBase is the base of a call that names none.
	callOrder(toolTable tools, std::string defaultBase);

	// Of the params of a tools/call. Arguments that cannot be read count as writing the call's base.
	reach reachOf(const Json& parameters) const;
	// What the later call touches, as long as the earlier one, sent before it, is not finished: where a path leads that
	// the earlier one may make a symlink cannot be told yet, so it may be anywhere.
	static reach reachBeside(const reach& later, const reach& earlier);
	static bool hasToWait(const reach& later, const reach& earlier);

private:
	toolTable tools;
	std::string defaultBase;

	void addCall(const std::string& tool, const Json& given, reach& reached) const;
	void addSteps(const std::string& tool, const Json& arguments, reach& reached) const;
};
