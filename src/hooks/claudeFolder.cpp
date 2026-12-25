#include "claudeFolder.h"

#include "fail.h"
#include "files.h"
#include "process.h"
#include "settingsFile.h"

namespace {
	const std::string FOLDER_VARIABLE = "CLAUDE_CONFIG_DIR";
}

claudeFolder claudeFolder::ofUser() {
	const std::string moved = process::environmentValue(FOLDER_VARIABLE);
	if(!moved.empty()) return {.path = moved, .project = ""};
	return {.path = settingsFile::expanded("~/.claude"), .project = ""};
}

claudeFolder claudeFolder::of(const std::string& project, const std::string& program) {
	if(project.empty()) return ofUser();
	if(!files::isFolder(project)) fail(program + ": no such folder: " + project);
	const std::string real = files::resolved(project).value_or(project);
	return {.path = real + "/.claude", .project = real};
}

std::string claudeFolder::scope() const {
	if(project.empty()) return "global";
	return "project " + project;
}

std::string claudeFolder::registrations() {
	const std::string moved = process::environmentValue(FOLDER_VARIABLE);
	if(!moved.empty()) return moved + "/.claude.json";
	return settingsFile::expanded("~/.claude.json");
}
