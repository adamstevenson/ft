#pragma once
#include "hookCall.h"

#include <memory>
#include <string>
#include <vector>

// Where Claude Code runs a hook.
struct hookPlace {
	// "PreToolUse", "PostToolUse" or "Stop"
	std::string event;
	// The tools it is for, '' at an event that has none.
	std::string matcher = "";
	// How long it may take, 0 for as long as Claude Code gives every hook.
	int seconds = 0;
	// What is shown while it runs, '' for nothing.
	std::string message = "";

	static constexpr const char* FT_EDITS = "mcp__ftmcp__ft_batch|mcp__ftmcp__ft_write";
	// And ft_replace, which says in which files it wrote, but not what.
	static constexpr const char* FT_CHANGES = "mcp__ftmcp__ft_batch|mcp__ftmcp__ft_write|mcp__ftmcp__ft_replace";
};

// One thing Claude Code runs at an event of a session. It is asked with the event's payload and answers through
// hookCall, or not at all.
class hook {
public:
	virtual ~hook() = default;
	virtual std::string name() const = 0;
	// What it does, in one line for a person.
	virtual std::string purpose() const = 0;
	virtual hookPlace place() const = 0;
	virtual void answer(const hookCall& call) const = 0;
};

namespace hookKinds {
	// Every hook below.
	std::vector<std::unique_ptr<hook>> all();

	// Before a Bash command: refuses one that edits a file in place, and one that would eat the memory of the machine.
	std::unique_ptr<hook> ftGuard();
	std::unique_ptr<hook> searchGuard();
	// Before ft_git: holds a commit of code until a review of it passes.
	std::unique_ptr<hook> reviewGate();
	// After a call of an ft tool: says, once a session each, how it is done with fewer calls.
	std::unique_ptr<hook> ftNudge();
	// After an edit: the house style in what it wrote, and a word on its comments.
	std::unique_ptr<hook> cleanCodeLint();
	std::unique_ptr<hook> cleanCodeNudge();
	// When a turn is about to end: holds it until a review of the code it touched passes.
	std::unique_ptr<hook> cleanCodeGate();
}
