#pragma once
#include "text.h"

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The environment of the running test, which the programs it starts get too.
namespace testEnvironment {
	void set(const std::string& name, const std::string& value);
	void unset(const std::string& name);
	// "NAME=value" for each variable, with these changed or added; one given nothing is left out.
	Strings with(const std::vector<std::pair<std::string, std::optional<std::string>>>& changes);
}

// Whether it comes to hold within so many seconds.
bool waitFor(const std::function<bool()>& holds, double seconds = 5);
