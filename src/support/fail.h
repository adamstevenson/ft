#pragma once
#include <functional>
#include <optional>
#include <string>

constexpr int FT_OK = 0;
constexpr int FT_ERROR = 1;
constexpr int FT_NO_MATCH = 2;

// A command that cannot go on: what the caller is told, and the exit code.
struct ftError {
	std::string message;
	int exitCode = FT_ERROR;
};

// Stops the running command with this message. The one place an error starts from.
[[noreturn]] void fail(const std::string& message, int exitCode = FT_ERROR);

// Runs the work and returns the error that stopped it, or nothing when it finished. The one place an
// error is caught, so no other file needs try or catch. An error of the standard library counts too.
std::optional<ftError> failureOf(const std::function<void()>& work);
