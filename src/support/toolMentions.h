#pragma once
#include "text.h"

#include <string>

// Keeps a tool that the user turned off out of what the server says. The server hides those tools once, when it starts;
// for the command line none is hidden, as ft has every command. Every text that sends its reader to another tool goes
// through here, a hint of its own at a time, so that it is left out whole when that tool is hidden.
class toolMentions {
public:
	// Names without their ft_.
	static void hide(const Strings& tools);
	static bool isHidden(const std::string& tool);
	// The text, or '' when it names a hidden tool, as ft_kill, ft kill or tool:"kill".
	static std::string advice(const std::string& text);
	// The parts of a hint that name no hidden tool, joined, with the lead before them; '' when none is left.
	static std::string advice(const std::string& lead, const std::string& separator, const Strings& parts);
	// The names that are not hidden, for a list of tools written without their ft_.
	static Strings shown(const Strings& tools);
};
