#pragma once
#include "ftResult.h"
#include "json.h"
#include "text.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

// One tool as it is served and called.
struct mcpTool {
	using Handler = std::function<ftResult(const Json& arguments)>;

	std::string name;
	std::string description;
	Json inputSchema;
	// A call that failed is an error (fail.h); one that found nothing is an answer.
	Handler answer;
	// Any call's result with its exit code, for ft_each and ft_retry; not set where answer serves for both.
	Handler outcome = nullptr;
	// From the tool's spec: the other names a parameter is given by, the flags read as a parameter's value, the path
	// parameters read from file when given as true, the parameters whose value the tool always applies, what true
	// stands for where another value is taken (paginate=true is every page), and the list piped text fills.
	Json synonyms = {};
	Json valueFlags = {};
	Json fileFlags = {};
	Json coveredParams = {};
	Json whenTrue = {};
	std::string primaryList = "";
	// Claude Code keeps such a tool in the prompt instead of deferring it behind ToolSearch.
	bool isAlwaysLoaded = false;
	// Why no call with these arguments can ever work, '' when one may; not set for a tool that cannot tell.
	std::function<std::string(const Json& arguments)> refusal = nullptr;

	const Json& parameters() const { return inputSchema["properties"]; }
	bool takes(const std::string& parameter) const { return parameters().has(parameter); }

	// A tool's name as a step gives it, http, ft_http or in full mcp__ftmcp__ft_http, less what stands before it.
	static std::string stepName(const std::string& given) {
		std::string name = given;
		if(text::startsWith(name, "mcp__")) name = name.substr(name.rfind("__") + 2);
		if(text::startsWith(name, "ft_")) return name.substr(3);
		return name;
	}
};

using toolTable = std::vector<std::shared_ptr<const mcpTool>>;

// The tool a step names without the ft_ prefix, nullptr when there is none.
inline const mcpTool* stepToolIn(const toolTable& tools, const std::string& stepName) {
	for(const std::shared_ptr<const mcpTool>& tool : tools) {
		if(mcpTool::stepName(tool->name) == stepName) return tool.get();
	}
	return nullptr;
}
