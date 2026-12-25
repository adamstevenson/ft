#pragma once
#include "text.h"

#include <string>
#include <sys/types.h>

// A project's check in the sandbox of the kernel. A process confines itself and for good, so leanft starts itself once
// more for it, as "leanft confined <folder> <program> <argument>...".
namespace confinedCheck {
	constexpr const char* ACTION = "confined";

	// Why the folder can have no sandbox here, '' when it can.
	std::string obstacle(const std::string& folder);
	// The command that runs the other one so.
	Strings command(const std::string& folder, const Strings& confined);
	// Asks such a command to end, and waits until it has ended what it started and removed its temporary folder.
	void askToEnd(pid_t started);
	// What it does; the arguments are those after the program's name.
	int run(const Strings& arguments);
}
