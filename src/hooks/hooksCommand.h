#pragma once
#include "claudeFolder.h"
#include "claudeSettings.h"
#include "switchCall.h"

#include <memory>
#include <string>
#include <vector>

// Turns the hooks of ft-hook on and off in Claude Code's settings, or says which of them are on.
class hooksCommand {
public:
	static std::string usage();
	// Whether the first argument asks for one of these and is no hook to run.
	static bool isAsked(const Strings& arguments);
	// The exit code.
	static int run(const Strings& arguments);

private:
	using Hooks = std::vector<std::unique_ptr<hook>>;

	switchCall call;
	claudeFolder folder;
	claudeSettings settings;
	Hooks hooks;

	explicit hooksCommand(const switchCall& call);
	int turnOn();
	int turnOff();
	int status() const;

	// "ft-hook (global)", and whether it is a dry run.
	std::string title() const;
	bool isOn(const hook& hook) const;
	bool isMeant(const hook& hook) const;
	// Those that are on now.
	Strings namesOn() const;
	// Says the outcome only once it is written.
	void save(const std::string& outcome) const;
	// The settings as a dry run leaves them, which stand behind all else it says.
	void sayPreview() const;
	// Names each command of the owner's that runs one of these hooks beside other work, and so stays as it is.
	void sayShared(const Strings& names, const std::string& outcome) const;
	// The same for those of another installation, when the call is for the hooks of one alone.
	void sayOthers(const Strings& kept);
	// Says what to do about a command whose program is not there.
	void sayMissing(const hook& hook) const;
	void sayMissing(const hook& hook, const std::string& command) const;
	void sayNotes() const;
	void sayRest() const;
};
