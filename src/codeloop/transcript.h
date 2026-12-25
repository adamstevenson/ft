#pragma once
#include "json.h"

#include <string>
#include <string_view>

// What was said in one run, a line of JSON each: every event of Claude Code as it came, and what codeloop did between
// them, as {"type":"codeloop","event":...}. It stays when the run is over, and only its owner can read it.
class transcript {
public:
	// A new file in ~/.local/state/ft/codeloop. Fails when none can be made.
	transcript();

	const std::string& path() const { return ownPath; }
	void addEvent(std::string_view line);
	// The fields go beside the name of the event.
	void addOwn(const std::string& event, const Json& fields = Json::object());

private:
	std::string ownPath;
	bool isBroken = false;
};
