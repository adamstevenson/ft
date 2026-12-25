#pragma once
#include "ftResult.h"
#include "json.h"
#include "text.h"

#include <string>

// ft_git: a narrow git face so a session with no shell can inspect and record its work. Allowed: every command that
// only reads (gitReads), and add, restore and commit within limits: a commit names its message and does not amend,
// and restore only unstages (--staged, never --worktree). Everything that rewrites history, discards uncommitted
// work or talks to a remote stays with the owner. The arguments go to git directly, so a commit message needs no
// quoting, and the output is capped the way ft_run caps it.
class gitRun {
public:
	static ftResult run(const Json& arguments);
};

// The git commands that only read: none can write a ref, the index or the worktree. tag and branch read only in list
// form; given a name without a listing option they create, and with -d or -m they delete or rename. ft_git runs these
// beside add, restore and commit; a step runs only these.
class gitReads {
public:
	// A call's args as git's words. A reading command written as one text ("log --oneline -5") is split as a shell would,
	// and a leading "git" left out. A writing one stays as given, as the review gate reads a commit's args as a list.
	static Strings words(const Json& arguments);
	// Why args are no git command at all, whichever it was to be: shell syntax, or an option before the subcommand.
	static std::string formProblem(const Strings& command);
	// Why git may have failed on a word that began with %: a space cut it off from the --format= before it. '' for none.
	static std::string splitLayout(const Strings& command);
	// '' when the command only reads, else why it does not.
	static std::string refusal(const Strings& command);
	// The refusal of a step's git, with what a step may run; '' when it only reads. runner is "a step" or "a pipe step".
	static std::string stepRefusal(const Json& step, const std::string& runner);
	// Whether git <subcommand> reads in some form, so a refusal of it is about its options.
	static bool isReader(const std::string& subcommand);
	// "status, diff, ..., grep, config to read, and tag and branch in list form"
	static std::string described();
};
