#pragma once
#include "text.h"

#include <string>

// php held to one folder: no php.ini, no shell, no network, no other file, 64 MB of memory.
namespace phpSandbox {
	// php's own options for it, which stand before the script.
	Strings options(const std::string& folder, long long seconds);
	// Why php cannot be held to the folder, '' when it can.
	std::string problemWith(const std::string& folder);
}
