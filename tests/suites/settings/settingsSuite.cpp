#include "settingsSuite.h"

#include "process.h"
#include "regex.h"
#include "toolGroups.h"

#include <algorithm>

const std::string settingsSuite::RELAY = "/bin/echo";

std::string settingsSuite::file() {
	return process::environmentValue("XDG_CONFIG_HOME") + "/ft/config.json";
}

void settingsSuite::use(testCase& test, const Json& settings) {
	test.write(file(), settings.plain() + "\n");
}

Json settingsSuite::off(const Strings& names) {
	return Json::object({{"relay", RELAY}, {"tools", Json::object({{"off", names}})}});
}

Json settingsSuite::only(const Strings& names) {
	return Json::object({{"relay", RELAY}, {"tools", Json::object({{"only", names}})}});
}

Strings settingsSuite::allBut(const Strings& tools) {
	Strings names;
	for(const std::string& tool : toolGroups::toolNames()) {
		if(!text::isOneOf(tool, tools)) names.push_back("ft_" + tool);
	}
	std::sort(names.begin(), names.end());
	return names;
}

settingsSuite::offer settingsSuite::offer::of(mcpClient& server) {
	const Json started = server.request("initialize", Json::object());
	const Json listed = server.request("tools/list", Json::object());
	return {started["result"]["instructions"].text(), listed["result"]["tools"].items()};
}

Strings settingsSuite::offer::names() const {
	Strings names;
	for(const Json& tool : tools) names.push_back(tool["name"].text());
	std::sort(names.begin(), names.end());
	return names;
}

std::string settingsSuite::offer::descriptionOf(const std::string& name) const {
	for(const Json& tool : tools) {
		if(tool["name"] == name) return tool["description"].text();
	}
	return "";
}

Strings settingsSuite::offer::placesNaming(const std::string& tool) const {
	Strings places;
	if(isNamedIn(instructions, tool)) places.push_back("the instructions");
	for(const Json& served : tools) {
		if(isNamedIn(served["description"].text() + "\n" + served["inputSchema"].plain(), tool)) {
			places.push_back(served["name"].text());
		}
	}
	return places;
}

bool settingsSuite::isNamedIn(const std::string& text, const std::string& tool) {
	return regex::matches("~(?<![a-z])ft[_ ]" + tool + R"re((?![a-z_])|tool:\\*")re" + tool + "\\b~", text);
}
