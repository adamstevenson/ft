#pragma once
#include "mcpSuite.h"

#include <string>

// Calls of ft_batch and the operations in them.
namespace batchCalls {
	inline Json replacing(const std::string& anchor, const std::string& with) {
		return Json::object({{"op", "replace"}, {"anchor", anchor}, {"with", with}});
	}

	inline Json deleting(const std::string& anchor) {
		return Json::object({{"op", "delete"}, {"anchor", anchor}});
	}

	// One file and its operations, a list, or whatever is given in their place.
	inline mcpClient::reply batch(const std::string& file, const Json& operations) {
		return mcpSuite::callTool("ft_batch", Json::object({{file, operations}}));
	}

	// Files and other parameters, their paths relative to the base.
	inline mcpClient::reply batchIn(const std::string& base, const Json& parameters) {
		return mcpSuite::callTool("ft_batch", Json::object({{"base", base}}).with(parameters));
	}
}
