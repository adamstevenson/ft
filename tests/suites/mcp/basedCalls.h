#pragma once
#include "files.h"
#include "mcpCalls.h"

#include <initializer_list>
#include <string>
#include <utility>

// Calls with the test's folder as their base, in servers that run elsewhere, so a relative path is found through the
// base alone.
namespace basedCalls {
	using mcpCalls::step;
	using parameters = std::initializer_list<std::pair<std::string, Json>>;

	inline mcpClient::reply callInBase(const std::string& tool, const Json& arguments) {
		return mcpSuite::callTool(tool, Json::object({{"base", files::currentFolder()}}).with(arguments), "/");
	}

	inline mcpClient::reply callInBase(const std::string& tool, parameters given) {
		return callInBase(tool, Json::object(given));
	}

	inline mcpClient::reply pipeInBase(std::initializer_list<Json> steps) {
		return callInBase("ft_pipe", Json::object({{"steps", Json::list(steps)}}));
	}
}
