#pragma once
#include "hook.h"
#include "hookUse.h"
#include "json.h"
#include "text.h"

#include <functional>
#include <optional>
#include <string>

// Claude Code's settings.json with hooks and permissions put in or taken out. Every other key, hook and permission
// stays as it is. A hook is known by words its command runs one after the other, "ft-hook ftGuard", with the first one
// named with or without its folder; so turning it on again adds nothing twice, and a text that mentions it is no hook.
// A command of the owner's that does other work beside running a hook stays too, whatever is turned on or off.
class claudeSettings {
public:
	// The file's settings, none for a file that is not there. One that is not valid JSON, that gives a key twice, or
	// whose hooks and permissions have not the shape Claude Code gives them, is refused. The messages and the copies
	// are named after the program.
	claudeSettings(const std::string& path, const std::string& program);

	// From here on a hook is only known when its command calls the program with these paths, so that those of another
	// installation are the owner's; without a path every program counts.
	void heedOnly(const Strings& paths) { heeded = paths; }

	// A command at such a place, as settings.json and the head of an agent's file have it.
	static Json entryOf(const hookPlace& place, const std::string& command);
	// Any other command that only runs one of the known ones gives way to this one. Without such a command, one that does
	// more than that runs the hook already, and nothing changes.
	void putHook(const hookPlace& place, const std::string& command, const Strings& known);
	void takeHook(const std::string& event, const Strings& known);
	// The command of the first such hook, '' for none.
	std::string hookCommand(const std::string& event, const Strings& known) const;
	// The first command that runs such a hook and does nothing else, which is one to take out, '' for none.
	std::string plainCommand(const std::string& event, const Strings& known) const;
	// The first command that runs such a hook and does other work as well, '' for none.
	std::string sharedCommand(const std::string& event, const Strings& known) const;

	// The kind is "allow" or "deny". Adding answers with the entries that were not there before.
	Strings permissions(const std::string& kind) const;
	Strings addPermissions(const std::string& kind, const Strings& entries);
	void takePermissions(const std::string& kind, const Strings& entries);

	// The agent a session runs as, '' for none.
	std::string agent() const;
	void setAgent(const std::string& name);

	bool hasChanged() const;
	// As the file would read, indented by two spaces.
	std::string text() const;
	// Writes the file whole or not at all, and fails when another program changed it since it was read here. What it
	// held is kept beside it, as <path>.bak-<program>-<time>; answers where, '' for a file that was not there. An
	// earlier copy is never written over, and nobody can read this one who cannot read the file.
	std::string save() const;
	// Makes such a copy of any file; where it is.
	static std::string copyOf(const std::string& path, const std::string& program);

private:
	std::string path;
	std::string program;
	// What the file held, nothing for one that was not there.
	std::optional<std::string> bytesRead;
	Json settings;
	std::string before;
	Strings heeded;

	hookUse useOf(const Json& hook, const Strings& known) const;
	Json othersIn(const Json& hooks, const Strings& known) const;
	Json withoutHook(const Json& entries, const Strings& known) const;
	std::string firstCommand(const std::string& event, const Strings& known,
		const std::function<bool(const hookUse&)>& isMeant) const;

	std::optional<std::string> content() const;
	Json parsed(const std::string& bytes) const;
	void requireShape(const std::string& key, const Strings& lists) const;
	// Whether the file took the settings, and the mode and owner that belong at the target.
	bool isFilled(const std::string& file, const std::string& target) const;
	[[noreturn]] void failToWrite(const std::string& file) const;
};
