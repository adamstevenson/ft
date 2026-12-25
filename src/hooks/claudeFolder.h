#pragma once
#include <string>

// A folder Claude Code reads settings from: the user's own, or the one of a project.
struct claudeFolder {
	std::string path;
	// The project's folder, '' for the user's own settings.
	std::string project;

	// CLAUDE_CONFIG_DIR, else ~/.claude.
	static claudeFolder ofUser();
	// The user's own when no project is named. program is what the refusal of a folder that is not there starts with.
	static claudeFolder of(const std::string& project, const std::string& program);

	std::string settings() const { return path + "/settings.json"; }
	// "global", "project /srv/shop"
	std::string scope() const;
	// Where Claude Code keeps what `claude mcp add` registered.
	static std::string registrations();
};
