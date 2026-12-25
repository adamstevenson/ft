#pragma once
#include "text.h"

#include <string>

// What the hooks take from the user's own settings of ft, which are in $XDG_CONFIG_HOME/ft or ~/.config/ft. With a
// config.json that is wrong they work as if it said nothing, and say so on stderr: a hook is no place to stop a
// session.
namespace hookSettings {
	// What the gates' reviewer and cleanCodeNudge look for: the text of review-pass.md there, else the built-in one.
	std::string reviewPass();
	// The program that runs a command on another machine, named by "relay" in config.json or in the file FT_CONFIG names;
	// its whole path, '' for none.
	std::string relay();
	// The ft tools the user turned off there, without their ft_.
	Strings toolsOff();
}
