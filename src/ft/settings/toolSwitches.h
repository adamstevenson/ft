#pragma once
#include "json.h"
#include "text.h"

#include <string>

// The "tools" section of the settings, {"only": [...], "off": [...]}, as ft tools changes it. Names are those the
// settings take: a group's, or a tool's with or without ft_, which is written with it.
class toolSwitches {
public:
	explicit toolSwitches(const Json& section) : section(section) {}

	void turnOff(const std::string& name);
	void turnOn(const std::string& name);
	// Null when the section says nothing any more.
	const Json& result() const { return section; }

private:
	Json section;

	Strings namesIn(const std::string& key) const;
	void setNames(const std::string& key, const Strings& names);
	// The names that turn off what is off now, but for these tools.
	Strings offWithout(const Strings& tools) const;
};
