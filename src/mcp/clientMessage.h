#pragma once
#include "json.h"

#include <string>
#include <vector>

// A JSON-RPC message a client sent.
struct clientMessage {
	// A line whose memory is worth giving back to the system.
	static constexpr std::size_t LARGE_LINE = 1024 * 1024;

	// Null when it cannot be read.
	Json request;
	// The reply to a message that cannot be read, else null.
	Json failure;
	// Whether the line it came in is.
	bool isLarge = false;

	// The messages one line holds, at least one: several in a list, as the protocol version 2025-03-26 lets a client
	// send them.
	static std::vector<clientMessage> allIn(const std::string& line);
	// The first of them.
	static clientMessage of(const std::string& line);

	bool asksForReply() const { return !failure.isNull() || request.has("id"); }
};
