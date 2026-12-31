#pragma once
#include "orderedMap.h"
#include "text.h"

#include <optional>
#include <string>

// A call of a program that turns entries of Claude Code's settings on and off: an action, the names it is for, and
// options anywhere after it.
struct switchCall {
	std::string action;
	Strings names;
	// --project <folder> and --dry-run, which each of these programs takes.
	std::string project;
	bool isDry = false;
	// The path of each --calling.
	Strings called;
	// The program's own options that were given, "--model" with its value and "--ft-only" with none.
	orderedMap<std::string, std::string> options;

	struct ownOptions {
		Strings valued;
		Strings bare;
	};

	// The call in the arguments, of which there is at least one. Fails in the program's name for an option there is not,
	// or one without its value.
	static switchCall of(const std::string& program, const Strings& arguments, const ownOptions& own);
	// The paths of a program that "off" is given with --calling, which may stand there more than once; none without it.
	// Fails for another action.
	static constexpr const char* CALLING = "--calling";
	Strings pathsCalled(const std::string& program) const;
	// Fails for a name that is none of these.
	void requireNames(const std::string& program, const std::string& what, const Strings& known) const;
};

// What these programs print of a change.
namespace switchReport {
	void say(const std::string& line);
	// "leanft (global)", "leanft (project /srv/shop), nothing written"
	std::string title(const std::string& program, const std::string& scope, bool isDry);
	// "[x] " or "[ ] "
	std::string mark(bool isOn);
	// The file that was written, and the copy of what it held.
	void saySaved(const std::string& settings, const std::string& backup);
}
