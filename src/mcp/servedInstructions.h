#pragma once
#include "mcpTool.h"
#include "text.h"

#include <string>

// What Claude Code puts in the system prompt for this server, put together from what holds for the tools that are
// served.
//
// The ft tools are deferred, so a model that loads them one ToolSearch at a time pays a round trip for each, and one
// that calls a tool it never loaded guesses its parameters. An ft_pipe step names any tool, loaded or not, and
// ft_pipe's description lists every tool's parameter names, so independent questions go in one ft_pipe call with no
// ToolSearch at all.
class servedInstructions {
public:
	// Claude Code cuts server instructions at this many characters.
	static constexpr std::size_t MOST_CHARACTERS = 2048;
	// The tools most tasks use, without their ft_. They sit in the prompt prefix that every turn re-reads from cache, so a
	// run pays no ToolSearch round trip for them and no cache write of their schemas.
	static const Strings ALWAYS_LOADED;

	static std::string text(const toolTable& tools);
};
