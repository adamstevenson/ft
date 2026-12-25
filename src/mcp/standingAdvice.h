#pragma once
#include <string>

// Advice a tool gives in the same words whatever its call found. A tool runs on its own and cannot know what was said
// before; on every listing the advice is paid for again and read past, so the server lets it through once a session.
class standingAdvice {
public:
	// The reply less the notes that repeat advice this session was already given, in it or before it.
	std::string saidOnce(const std::string& reply);

private:
	bool isGiven = false;
};
