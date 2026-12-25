#pragma once
#include <optional>
#include <string>

// How many lines a file of any size holds, read in order a small piece at a time.
namespace lineCount {
	// The newline-terminated lines plus an unterminated last line; nothing for a binary file and for one that cannot be
	// read.
	std::optional<long long> of(const std::string& path);
}
