#pragma once
#include "json.h"
#include "text.h"

#include <string>

// The parameters that mean the same in every tool, which the MCP server's instructions describe once.
class sharedParams {
public:
	// The two names a file set goes by; a call may give either.
	static const Strings FILE_SETS;

	// A command's parameter that means what the shared one means: its type and description, with the command's
	// own CLI facts (cli, path, required, placeholder) added.
	static Json param(const std::string& name, const Json& cliFacts);
	// The served schema of a shared parameter: its type, and a list's item type; no description.
	static Json property(const std::string& name);
	// The coveredParams entry of a switch the command never turns off: given as true it is dropped, with this note.
	static Json alwaysOn(const std::string& note);
	// Puts the parameters of one table, or the facts of one parameter, into another.
	static void addFields(Json& target, const Json& added);
};

// The ft_* tool table, derived from the commands' own specs.
class ftSchema {
public:
	static const Strings TOOL_ORDER;

	static Json tools();
	// One tool: name, description and JSON-Schema input for the MCP listing, plus the per-parameter translation
	// ftmcp needs to build the CLI call.
	static Json tool(const std::string& name, const Json& spec);
};
