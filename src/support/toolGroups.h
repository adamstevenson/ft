#pragma once
#include "orderedMap.h"
#include "text.h"

#include <string>

// The tools of the MCP server in groups, by which the settings file turns several of them on or off at once. Each tool
// is in exactly one group. Tools are listed without their ft_.
class toolGroups {
public:
	// The tool that needs a program of the user's, the relay it hands its command to.
	static constexpr const char* RELAYED = "rs";

	// Group => its tools.
	static const orderedMap<std::string, Strings>& all();
	static Strings toolNames();
	static bool isGroup(const std::string& name);
	// The tools a name in the settings stands for: a group's, or the one tool, whose name may start with ft_. None for a
	// name that is neither. "run" is the group; the tool in it is "ft_run".
	static Strings toolsOf(const std::string& name);
	// The group a tool is in, '' for a name that is no tool.
	static std::string groupOf(const std::string& tool);
	// '"kil" is neither a tool nor a group (did you mean "ft_kill"?); the groups are ...', for a name that is neither.
	static std::string unknownNameWords(const std::string& name);
};
