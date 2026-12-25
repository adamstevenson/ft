#include "toolSwitches.h"

#include "toolGroups.h"

#include <algorithm>

namespace {
	const std::string OFF = "off";
	const std::string ONLY = "only";

	std::string writtenName(const std::string& name) {
		if(toolGroups::isGroup(name)) return name;
		return "ft_" + toolGroups::toolsOf(name)[0];
	}

	Strings toolsOfAll(const Strings& names) {
		Strings tools;
		for(const std::string& name : names) {
			const Strings named = toolGroups::toolsOf(name);
			tools.insert(tools.end(), named.begin(), named.end());
		}
		return tools;
	}

	bool areAllIn(const Strings& tools, const Strings& others) {
		return std::all_of(tools.begin(), tools.end(),
			[&](const std::string& tool) { return text::isOneOf(tool, others); });
	}

	// The list with the name at its end, in place of the names that it covers; as it is when it covers the name.
	Strings withName(Strings names, const std::string& name) {
		const Strings tools = toolGroups::toolsOf(name);
		if(areAllIn(tools, toolsOfAll(names))) return names;
		std::erase_if(names, [&](const std::string& there) { return areAllIn(toolGroups::toolsOf(there), tools); });
		names.push_back(writtenName(name));
		return names;
	}
}

void toolSwitches::turnOff(const std::string& name) {
	setNames(OFF, withName(namesIn(OFF), name));
}

void toolSwitches::turnOn(const std::string& name) {
	setNames(OFF, offWithout(toolGroups::toolsOf(name)));
	if(section.has(ONLY)) setNames(ONLY, withName(namesIn(ONLY), name));
	if(section.size() == 0) section = nullptr;
}

Strings toolSwitches::namesIn(const std::string& key) const {
	return section[key].texts();
}

void toolSwitches::setNames(const std::string& key, const Strings& names) {
	if(!names.empty()) {
		section[key] = names;
	} else if(section.has(key)) {
		section.fields().erase(key);
	}
}

Strings toolSwitches::offWithout(const Strings& tools) const {
	Strings left;
	for(const std::string& name : namesIn(OFF)) {
		const Strings named = toolGroups::toolsOf(name);
		const bool isTouched = std::any_of(named.begin(), named.end(),
			[&](const std::string& tool) { return text::isOneOf(tool, tools); });
		if(!isTouched) {
			left.push_back(name);
			continue;
		}
		for(const std::string& tool : named) {
			if(!text::isOneOf(tool, tools)) left.push_back(writtenName("ft_" + tool));
		}
	}
	return left;
}
