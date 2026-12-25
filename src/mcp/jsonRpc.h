#pragma once
#include "json.h"

#include <string>

// The replies of JSON-RPC, in which MCP speaks.
namespace jsonRpc {
	constexpr int PARSE_ERROR = -32700;
	constexpr int INVALID_REQUEST = -32600;
	constexpr int METHOD_NOT_FOUND = -32601;
	constexpr int INTERNAL_ERROR = -32603;

	inline Json result(const Json& id, const Json& content) {
		return Json::object({{"jsonrpc", "2.0"}, {"id", id}, {"result", content}});
	}

	inline Json error(const Json& id, int code, const std::string& message) {
		const Json reason = Json::object({{"code", code}, {"message", message}});
		return Json::object({{"jsonrpc", "2.0"}, {"id", id}, {"error", reason}});
	}
}
