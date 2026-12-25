#include "ftSettings.h"

#include "process.h"
#include "settingsFile.h"
#include "toolGroups.h"
#include "wallClock.h"

#include <algorithm>

namespace {
	const Strings TOP_KEYS = {"tools", "exec", "relay", "zone"};
	const Strings TOOLS_KEYS = {"only", "off"};
	const Strings EXEC_KEYS = {"programs"};

	std::string quoted(const std::string& name) {
		return Json(name).plain();
	}

	void requireKnownKeys(const Json& section, const std::string& where, const Strings& known) {
		for(const auto& [key, value] : section.fields()) {
			if(text::isOneOf(key, known)) continue;
			settingsFile::refuse("it has the key " + quoted(key) + where + ", which means nothing there; the keys are "
				+ text::join(", ", known));
		}
	}

	// An empty object for a section that is not there.
	Json sectionOf(const Json& document, const std::string& key, const Strings& known) {
		const Json& section = document[key];
		if(!document.has(key)) return Json::object();
		if(!section.isObject()) settingsFile::refuse(quoted(key) + " has to be an object, {...}");
		requireKnownKeys(section, " in " + quoted(key), known);
		return section;
	}

	Strings namesIn(const Json& section, const std::string& sectionName, const std::string& key) {
		const Json& names = section[key];
		const bool isTextList = names.isList() && std::all_of(names.items().begin(), names.items().end(),
			[](const Json& name) { return name.isText(); });
		if(section.has(key) && !isTextList) {
			settingsFile::refuse(sectionName + "." + key + " has to be a list of names, [\"...\"]");
		}
		return names.texts();
	}

	std::string textIn(const Json& document, const std::string& key) {
		if(!document.has(key)) return "";
		std::string value;
		if(document[key].isText()) value = document[key].text();
		if(value.empty()) settingsFile::refuse(quoted(key) + " has to be a text that is not empty");
		return value;
	}

	Strings toolsNamed(const Json& section, const std::string& key) {
		Strings tools;
		for(const std::string& name : namesIn(section, "tools", key)) {
			const Strings named = toolGroups::toolsOf(name);
			if(named.empty()) settingsFile::refuse("in tools." + key + ", " + toolGroups::unknownNameWords(name));
			tools.insert(tools.end(), named.begin(), named.end());
		}
		return tools;
	}

	// What off names, and with "only" every tool that it does not name.
	Strings toolsOffIn(const Json& section) {
		const Strings only = toolsNamed(section, "only");
		const Strings off = toolsNamed(section, "off");
		Strings left;
		for(const std::string& tool : toolGroups::toolNames()) {
			const bool isLeftOut = section.has("only") && !text::isOneOf(tool, only);
			if(isLeftOut || text::isOneOf(tool, off)) left.push_back(tool);
		}
		return left;
	}

	Strings programsIn(const Json& section) {
		const Strings programs = namesIn(section, "exec", "programs");
		for(const std::string& program : programs) {
			const bool isBareName = !program.empty() && program.find_first_of("/ \t\r\n") == text::npos;
			if(isBareName) continue;
			settingsFile::refuse("exec.programs names " + quoted(program)
				+ "; a program is given by its name alone, as it is found on PATH, without a folder or arguments");
		}
		return programs;
	}

	std::string zoneIn(const Json& document) {
		const std::string zone = textIn(document, "zone");
		if(!zone.empty() && !wallClock::isZone(zone)) {
			settingsFile::refuse("\"zone\" is " + quoted(zone) + ", which this machine does not know; give a tz database name "
				"such as Europe/London");
		}
		return zone;
	}
}

ftSettings ftSettings::of(const Json& document) {
	requireKnownKeys(document, "", TOP_KEYS);
	ftSettings settings;
	settings.off = toolsOffIn(sectionOf(document, "tools", TOOLS_KEYS));
	settings.addedPrograms = programsIn(sectionOf(document, "exec", EXEC_KEYS));
	settings.relayProgram = settingsFile::expanded(textIn(document, "relay"));
	settings.shownZone = zoneIn(document);
	return settings;
}

bool ftSettings::serves(const std::string& tool) const {
	return isOn(tool) && (tool != toolGroups::RELAYED || !relayPath().empty());
}

std::string ftSettings::relayPath() const {
	const std::string given = process::environmentValue("FTMCP_RS_BINARY");
	if(!given.empty()) return process::find(given);
	if(relayProgram.empty()) return "";
	return process::find(relayProgram);
}

const ftSettings& ftSettings::current() {
	static const ftSettings settings = of(settingsFile::document());
	return settings;
}
