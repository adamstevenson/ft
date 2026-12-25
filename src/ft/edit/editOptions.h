#pragma once
#include "json.h"

#include <string>

// Parameters that several of the editing commands take, described in the same words.
namespace editOptions {
	inline Json flag(const std::string& cli, const std::string& description) {
		return Json::object({{"type", "boolean"}, {"cli", cli}, {"description", description}});
	}

	inline Json allowInvalid() {
		return flag("--allow-invalid", "Write even if the result does not parse");
	}

	inline Json diff() {
		return Json::object({{"type", "boolean"}, {"cli", "--diff"}, {"mcp", false},
			{"description", "Also print the unified diff (off by default)"}});
	}
}
