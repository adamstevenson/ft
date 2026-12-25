#include "mcpRegistrations.h"

#include "files.h"
#include "process.h"
#include "text.h"

namespace {
	Json parsedFile(const std::string& path) {
		return Json::parse(files::read(path).value_or("")).value;
	}
}

mcpRegistrations::mcpRegistrations(const claudeFolder& folder) {
	const Json known = parsedFile(claudeFolder::registrations());
	servers = servers.with(known["mcpServers"]);
	if(folder.project.empty()) return;
	servers = servers.with(known["projects"][folder.project]["mcpServers"]);
	const Json shared = parsedFile(folder.project + "/.mcp.json");
	servers = servers.with(shared["mcpServers"]);
}

std::string mcpRegistrations::foundProgram() {
	const std::string onPath = process::find("ft-mcp");
	if(!onPath.empty()) return onPath;
	return process::find(files::folderOf(process::ownPath()) + "/ft-mcp");
}

std::string mcpRegistrations::commandFor(const std::string& program) {
	std::string word = "<path of ft-mcp>";
	if(!program.empty()) word = text::shellWord(program);
	return std::string("claude mcp add --scope user ") + FT + " -- " + word;
}

std::string mcpRegistrations::transport(const std::string& server) const {
	if(servers[server].has("type")) return servers[server]["type"].text();
	return "stdio";
}
