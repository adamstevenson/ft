#pragma once
#include "json.h"
#include "loopCall.h"
#include "text.h"

#include <string>

// How Claude Code is started for a run: spoken to in lines of JSON, with ft-mcp for its only tools, with nothing of the
// user's or the project's settings, and with the hook that runs the tests after an edit. Settings of the project are
// left out for the sandbox's sake as well: the model can write them, and Claude Code would run their hooks outside of
// it.
class claudeCommand {
public:
	// Fails when claude or ft-mcp is not there.
	explicit claudeCommand(const loopCall& call);

	// The program, then its arguments.
	const Strings& words() const { return line; }
	const std::string& systemPrompt() const { return prompt; }
	const Json& settings() const { return hooks; }
	// The MCP servers it gets.
	const Json& servers() const { return configuration; }

	// Replaces this process with it, in the project and with a folder for its temporary files. Returns the exit code of
	// a program that could not be started.
	int become(const std::string& temporary) const { return become(line, temporary); }
	// The same with ft-mcp, in its sandbox, as Claude Code starts it.
	int becomeServer(const std::string& temporary) const { return become(serverLine, temporary); }

private:
	std::string folder;
	Strings line;
	Strings serverLine;
	std::string prompt;
	Json hooks;
	Json configuration;

	int become(const Strings& command, const std::string& temporary) const;
};
