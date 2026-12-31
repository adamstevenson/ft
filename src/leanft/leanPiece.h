#pragma once
#include "leanInstallation.h"

#include <memory>
#include <string>
#include <vector>

// One of the things leanft does to a session, which can be on or off by itself.
class leanPiece {
public:
	virtual ~leanPiece() = default;
	virtual std::string name() const = 0;
	// What it does, in one line for a person.
	virtual std::string purpose() const = 0;
	// Whether it changes the session itself, and so is on when leanft is turned on as a whole.
	virtual bool isOfSession() const { return true; }
	virtual bool isOn(const leanInstallation& installation) const = 0;
	// How it is set up, or what is wrong with it; '' when there is nothing to say.
	virtual std::string detail(const leanInstallation& installation) const = 0;
	// The options it follows, so that a call that gives one renews it.
	virtual Strings options() const = 0;
	virtual void turnOn(leanInstallation& installation) const = 0;
	virtual void turnOff(leanInstallation& installation) const = 0;
	// Whether it is a hook of settings.json, whose command names the program it is of.
	virtual bool isHook() const { return false; }
	// Of a hook: the first command that runs it, the first that does nothing else, and one of the owner's that does so
	// beside other work, which nothing here changes; '' for none.
	virtual std::string hookCommand(const leanInstallation&) const { return ""; }
	virtual std::string plainCommand(const leanInstallation&) const { return ""; }
	virtual std::string sharedCommand(const leanInstallation&) const { return ""; }
};

namespace leanPieces {
	constexpr const char* AGENT = "agent";
	constexpr const char* CHECK = "check";
	constexpr const char* GATE = "gate";
	constexpr const char* ALLOW = "allow";
	constexpr const char* DENY = "deny";
	constexpr const char* HELPER = "helper";

	// The server is the ft-mcp an agent that lists its tools takes them from, '' for none.
	std::vector<std::unique_ptr<leanPiece>> all(const std::string& server);
}
