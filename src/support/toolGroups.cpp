#include "toolGroups.h"

#include "json.h"

#include <algorithm>

namespace {
	const std::string PREFIX = "ft_";
	// Up to this a known name is too far from the one given to be meant by it.
	constexpr double SIMILAR_PERCENT = 60;

	// The group or tool whose name is like this one, '' for none.
	std::string closestTo(const std::string& name) {
		Strings known = toolGroups::all().keys();
		for(const std::string& tool : toolGroups::toolNames()) known.push_back(PREFIX + tool);
		std::string closest;
		double most = SIMILAR_PERCENT;
		for(const std::string& candidate : known) {
			const double asGiven = text::similarPercent(name, candidate);
			const double percent = std::max(asGiven, text::similarPercent(PREFIX + name, candidate));
			if(percent <= most) continue;
			most = percent;
			closest = candidate;
		}
		return closest;
	}
}

// read holds what only looks at files. A tool that can write a file is in edit or files, one that starts programs in
// run. ft_pipe is in read, as it runs no step whose own tool is off.
const orderedMap<std::string, Strings>& toolGroups::all() {
	static const orderedMap<std::string, Strings> groups = {
		{"read", {"show", "grep", "ls", "find", "outline", "index", "def", "stat", "du", "hash", "diff", "stats", "tally",
			"table", "json", "tail", "secrets", "git_status", "pipe"}},
		{"edit", {"batch", "write", "replace", "encoding"}},
		{"files", {"rm", "mkdir", "mv", "cp", "chmod", "link", "tmp", "snapshot", "archive", "decode"}},
		{"system", {"ps", "port", "df", "limits", "env", "mem", "service", "cron", "sys", "whoami", "time", "wait", "kill"}},
		{"network", {"http", "dns", "tls", "reach"}},
		{"run", {"run", "exec", "test", "git", "each", "retry", "job", "rs"}},
	};
	return groups;
}

Strings toolGroups::toolNames() {
	Strings names;
	for(const auto& [group, tools] : all()) names.insert(names.end(), tools.begin(), tools.end());
	return names;
}

bool toolGroups::isGroup(const std::string& name) {
	return all().has(name);
}

Strings toolGroups::toolsOf(const std::string& name) {
	if(isGroup(name)) return all().get(name);
	std::string tool = name;
	if(text::startsWith(name, PREFIX)) tool = name.substr(PREFIX.size());
	if(groupOf(tool).empty()) return {};
	return {tool};
}

std::string toolGroups::groupOf(const std::string& tool) {
	const auto holdsTool = [&](const auto& group) { return text::isOneOf(tool, group.second); };
	const auto found = std::find_if(all().begin(), all().end(), holdsTool);
	if(found == all().end()) return "";
	return found->first;
}

std::string toolGroups::unknownNameWords(const std::string& name) {
	std::string suggestion;
	const std::string closest = closestTo(name);
	if(!closest.empty()) suggestion = " (did you mean " + Json(closest).plain() + "?)";
	return Json(name).plain() + " is neither a tool nor a group" + suggestion + "; the groups are "
		+ text::join(", ", all().keys()) + ", and ft help tools lists the tools in each";
}
