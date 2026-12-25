#pragma once
#include "claudeFolder.h"
#include "json.h"

#include <string>

// The MCP servers Claude Code knows: those registered for every project, and for the folder of a project its own too.
class mcpRegistrations {
public:
	explicit mcpRegistrations(const claudeFolder& folder);

	bool has(const std::string& server) const { return servers.has(server); }
	// "stdio", "http"; for a server that is registered.
	std::string transport(const std::string& server) const;

	// The server the ft tools are registered as.
	static constexpr const char* FT = "ftmcp";
	// The ft-mcp on PATH, else the one beside this program; '' for none.
	static std::string foundProgram();
	// The command line that registers this ft-mcp.
	static std::string commandFor(const std::string& program);

private:
	Json servers = Json::object();
};
