#include "testEnvironment.h"

#include "orderedMap.h"
#include "wallClock.h"

#include <cstdlib>

extern char** environ;

namespace {
	constexpr double LOOK_SECONDS = 0.01;
}

void testEnvironment::set(const std::string& name, const std::string& value) {
	::setenv(name.c_str(), value.c_str(), 1);
}

void testEnvironment::unset(const std::string& name) {
	::unsetenv(name.c_str());
}

Strings testEnvironment::with(const std::vector<std::pair<std::string, std::optional<std::string>>>& changes) {
	orderedMap<std::string, std::string> values;
	for(char** variable = environ; *variable != nullptr; variable++) {
		const Strings parts = text::split("=", *variable, 2);
		if(parts.size() == 2) values[parts[0]] = parts[1];
	}
	for(const auto& [name, value] : changes) {
		values.erase(name);
		if(value) values[name] = *value;
	}
	Strings variables;
	for(const auto& [name, value] : values) variables.push_back(name + "=" + value);
	return variables;
}

bool waitFor(const std::function<bool()>& holds, double seconds) {
	const double deadline = wallClock::preciseNow() + seconds;
	while(!holds()) {
		if(wallClock::preciseNow() > deadline) return false;
		wallClock::sleep(LOOK_SECONDS);
	}
	return true;
}
