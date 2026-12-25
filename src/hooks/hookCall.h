#pragma once
#include "json.h"
#include "text.h"

#include <string>
#include <string_view>

// What Claude Code hands a hook on stdin, and the answers a hook can give on stdout. A hook that prints nothing lets
// the session go on.
class hookCall {
public:
	explicit hookCall(Json payload) : payload(std::move(payload)) {}

	std::string tool() const { return std::string(payload["tool_name"].textView()); }
	const Json& input() const { return payload["tool_input"]; }
	// The command of a call of Bash; '' for any other tool.
	std::string shellCommand() const;
	// The session's id, less what a file name cannot hold; '' when there is none.
	std::string session() const;
	// Of the helper it was called in, one Claude handed work to; '' in the session itself, whose id the helper shares.
	std::string helper() const;
	// Whether the session's turn ends while such a helper is still at work, whose end wakes it again.
	bool isAwaitingHelper() const;
	// The folder the session works in.
	std::string folder() const;
	// Whether a path is in that folder. One that does not exist yet answers for where it would be.
	bool isBelowFolder(const std::string& path) const;
	// A path the call names, with the call's base before it when it is relative, as ft reads it, and without symlinks,
	// . and .., so that one file has one path. A link to a file of another extension stays, as its name tells the
	// language.
	std::string placed(const std::string& path) const;
	// Whether it is a call of ft_batch or ft_write, or of ft_replace, and one of these that was refused or a dry run.
	bool isEdit() const;
	bool isReplacement() const;
	bool wroteNothing() const;
	// The files ft_batch refused, placed; it may have written others.
	Strings refusedFiles() const;

	// Refuses the call before it runs.
	static void deny(const std::string& reason);
	// Tells the model something after the call.
	static void addContext(const std::string& context);
	// Keeps the turn from ending.
	static void holdTurn(const std::string& reason);

private:
	Json payload;

	// What ft_batch reports of each file; null for the answer of another tool.
	Json report() const;
};
