#pragma once
#include "json.h"

#include <functional>
#include <string>

// A JSON file in which a hook keeps what it knows of a session from one call to the next, since each call is a process
// of its own. Only its owner can read it.
class hookMemory {
public:
	explicit hookMemory(std::string path) : path(std::move(path)) {}
	// "<temporary folder>/<kind>-<session>.json"
	static hookMemory temporary(const std::string& kind, const std::string& session);

	// An empty object when there is none, or none that can be read.
	Json load() const;
	// Has the work change what is kept, and writes it whole or not at all; whether it was written. Claude Code runs the
	// hooks of parallel calls side by side, so the next one waits until this is done.
	[[nodiscard]] bool change(const std::function<void(Json& state)>& work) const;
	void forget() const;

private:
	std::string path;

	bool save(const Json& state) const;
};
