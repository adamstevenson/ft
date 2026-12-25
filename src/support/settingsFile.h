#pragma once
#include "json.h"

#include <string>

// The user's one JSON file of settings. No file is there until the user, or ft tools, makes one.
class settingsFile {
public:
	// $FT_CONFIG, else $XDG_CONFIG_HOME/ft/config.json, else ~/.config/ft/config.json.
	static std::string path();
	// Whether something is at the path, be it a broken link or what this user may not look at.
	static bool isThere();
	// Its content, an empty object when there is no file. A file that cannot be read, is no JSON object or gives a key
	// twice is an error.
	static Json document();
	// Stops with the file's path before the reason.
	[[noreturn]] static void refuse(const std::string& reason);
	// The path a text stands for, in which ~/ is the user's home folder.
	static std::string expanded(const std::string& path);
};
