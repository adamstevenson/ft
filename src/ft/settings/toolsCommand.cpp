#include "argParser.h"
#include "atomicFile.h"
#include "commands.h"
#include "fail.h"
#include "files.h"
#include "ftSettings.h"
#include "newFileMode.h"
#include "pathKind.h"
#include "process.h"
#include "settingsFile.h"
#include "toolGroups.h"
#include "toolSwitches.h"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace {
	const std::string USAGE = "usage: ft tools\n"
		"       ft tools off <name|group>...\n"
		"       ft tools on <name|group>...\n"
		"       ft tools reset";
	const std::string OFF = "off";
	const std::string ON = "on";
	const std::string RESET = "reset";
	const std::string SECTION = "tools";
	const std::string RECONNECT = "A session that is already open keeps the tools it started with until its MCP server is "
		"started again; in Claude Code, /mcp reconnects it.\n";
	constexpr std::size_t LINE_WIDTH = 100;
	constexpr mode_t NEW_FILE_MODE = 0666;

	class toolsCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	// Keeps the other calls of ft tools waiting for as long as it lives, as two at once would each write the file as
	// they read it and one change would be lost. The folder is locked, since the file is replaced and may not be there
	// yet. Where the system locks no folder, as on some network drives, the change is made without.
	class settingsLock {
	public:
		settingsLock() {
			const std::string folder = files::folderOf(settingsFile::path());
			if(!files::makeFolder(folder, 0777, true)) return;
			descriptor = ::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
			while(::flock(descriptor, LOCK_EX) != 0 && errno == EINTR) continue;
		}

		~settingsLock() {
			if(descriptor >= 0) ::close(descriptor);
		}

		settingsLock(const settingsLock&) = delete;
		settingsLock& operator=(const settingsLock&) = delete;

	private:
		int descriptor = -1;
	};

	std::string listed(const Strings& tools) {
		Strings names;
		for(const std::string& tool : tools) names.push_back("ft_" + tool);
		return text::join(" ", names);
	}

	// "  off  ft_http ft_dns", its further lines under the first name; '' for no tools.
	std::string stateLines(const std::string& state, const Strings& tools) {
		if(tools.empty()) return "";
		const std::string lead = "  " + text::padRight(state, 5);
		const std::string indent = text::repeat(" ", static_cast<long long>(lead.size()));
		return lead + text::replace("\n", "\n" + indent, text::wrap(listed(tools), LINE_WIDTH - lead.size())) + "\n";
	}

	std::string groupLines(const ftSettings& settings, const std::string& group) {
		Strings on;
		Strings off;
		for(const std::string& tool : toolGroups::toolsOf(group)) {
			if(settings.serves(tool)) {
				on.push_back(tool);
			} else {
				off.push_back(tool);
			}
		}
		return group + "\n" + stateLines(ON, on) + stateLines(OFF, off);
	}

	std::string countWords(const ftSettings& settings) {
		const Strings tools = toolGroups::toolNames();
		std::size_t served = 0;
		for(const std::string& tool : tools) served += settings.serves(tool);
		return std::to_string(served) + " of the " + std::to_string(tools.size()) + " tools are on";
	}

	// How many tools are on, and the file that says so.
	std::string stateWords(const ftSettings& settings) {
		if(settingsFile::isThere()) return countWords(settings) + ", as " + settingsFile::path() + " says.\n";
		return countWords(settings) + "; there is no settings file at " + settingsFile::path() + ".\n";
	}

	// Why ft_rs is off when no list says so, else ''.
	std::string relayWords(const ftSettings& settings) {
		if(!settings.isOn(toolGroups::RELAYED) || settings.serves(toolGroups::RELAYED)) return "";
		if(settings.relay().empty()) return "ft_rs is off because the settings name no \"relay\" program.\n";
		return "ft_rs is off because its relay, " + settings.relay() + ", is not there or cannot be run.\n";
	}

	bool namesRelayed(const Strings& names) {
		return std::any_of(names.begin(), names.end(),
			[](const std::string& name) { return text::isOneOf(toolGroups::RELAYED, toolGroups::toolsOf(name)); });
	}

	void printTools() {
		const ftSettings settings = ftSettings::of(settingsFile::document());
		std::string groups;
		for(const auto& [group, tools] : toolGroups::all()) groups += groupLines(settings, group);
		console::out(stateWords(settings) + groups + relayWords(settings));
	}

	void write(const Json& document) {
		std::string file = settingsFile::path();
		mode_t mode = newFileMode::allowed(NEW_FILE_MODE);
		if(settingsFile::isThere()) {
			// The file a link leads to is written, so that the link stays.
			file = files::resolved(file).value_or(file);
			if(const std::optional<struct stat> there = files::status(file)) mode = pathKind::modeOf(*there);
		} else if(!files::makeFolder(files::folderOf(file), 0777, true)) {
			fail("cannot create the folder " + files::folderOf(file) + ": " + files::lastProblem());
		}
		atomicFile::write(file, document.encoded(Json::PRETTY).value_or("") + "\n", mode);
	}

	// The document with its tools section put in place of the old one; null takes it out.
	Json withSection(Json document, const Json& section) {
		if(!section.isNull()) {
			document[SECTION] = section;
		} else if(document.has(SECTION)) {
			document.fields().erase(SECTION);
		}
		return document;
	}

	Json sectionAfter(const Json& section, const std::string& action, const Strings& names) {
		if(action == RESET) return nullptr;
		toolSwitches switches(section);
		for(const std::string& name : names) {
			if(toolGroups::toolsOf(name).empty()) fail(toolGroups::unknownNameWords(name));
			if(action == OFF) {
				switches.turnOff(name);
			} else {
				switches.turnOn(name);
			}
		}
		return switches.result();
	}

	void change(const std::string& action, const Strings& names) {
		const settingsLock untilWritten;
		const Json before = settingsFile::document();
		// A file with an error in it is for its owner to mend, and is not written over.
		ftSettings::of(before);
		const Json after = withSection(before, sectionAfter(before[SECTION], action, names));
		const ftSettings settings = ftSettings::of(after);
		std::string hint;
		if(action == ON && namesRelayed(names)) hint = relayWords(settings);
		if(after == before) {
			console::out("Nothing to change: " + stateWords(settings) + hint);
			return;
		}
		write(after);
		console::out(settingsFile::path() + " is written: " + countWords(settings) + ".\n" + hint + RECONNECT);
	}
}

commands::Made commands::tools() {
	return std::make_unique<toolsCommand>();
}

std::string toolsCommand::name() const {
	return "tools";
}

std::string toolsCommand::summary() const {
	return "show which ft_* tools the MCP server offers, and turn them on or off";
}

std::string toolsCommand::helpText() const {
	std::string groups;
	for(const auto& [group, tools] : toolGroups::all()) {
		const std::string lead = "  " + text::padRight(group, 9);
		const std::string indent = text::repeat(" ", static_cast<long long>(lead.size()));
		const std::string names = text::wrap(text::join(" ", tools), LINE_WIDTH - lead.size());
		groups += lead + text::replace("\n", "\n" + indent, names) + "\n";
	}
	return USAGE + "\n\n"
		"Lists the tools of the MCP server ft-mcp by group, on or off, or changes the settings file that\n"
		"says so: $FT_CONFIG, else $XDG_CONFIG_HOME/ft/config.json, else ~/.config/ft/config.json.\n"
		"A tool that is off is not offered to the model and cannot be called. The commands of ft itself\n"
		"are not affected.\n\n"
		"off turns tools off. on turns them on again, and adds them to \"only\" when the file has that\n"
		"list. reset removes the file's \"tools\" section, so every tool is on, ft_rs only with a\n"
		"\"relay\". The file's other keys are kept. The server reads the file when it starts, so an open\n"
		"session has to reconnect.\n\n"
		"The file is JSON. Written by hand it may also hold these keys:\n"
		"  \"tools\": {\"only\": [\"read\", \"edit\"]}    no other tools are on; \"off\" wins over \"only\"\n"
		"  \"exec\": {\"programs\": [\"mytool\"]}       programs ft_exec and ft_job run beside their own list\n"
		"  \"relay\": \"~/bin/my-relay\"              the program ft_rs gives its command to; none, no ft_rs\n"
		"  \"zone\": \"Europe/London\"                the zone ft time and ft cron show beside UTC\n\n"
		"A name is a tool, kill or ft_kill, or a group. run is the group; the tool is ft_run. The groups:\n"
		+ groups;
}

Json toolsCommand::spec() const {
	return Json::object({
		{"tool", nullptr},
		{"description", "Show which MCP tools are on, or turn them on or off."},
		{"params", Json::object({
			{"action", Json::object({{"type", "string"}, {"cli", "positional"},
				{"description", "off, on or reset; without it the tools are listed"}})},
			{"names", Json::object({{"type", "array"}, {"cli", "positional"},
				{"description", "The tools or groups to turn off or on"}})},
		})},
	});
}

int toolsCommand::run(const Strings& arguments) {
	const Strings given = argParser::parseSpec(spec(), arguments).positional;
	if(given.empty()) {
		printTools();
		return FT_OK;
	}
	const std::string& action = given[0];
	const Strings names(given.begin() + 1, given.end());
	const bool isSwitch = (action == OFF || action == ON) && !names.empty();
	if(!isSwitch && !(action == RESET && names.empty())) fail(USAGE);
	change(action, names);
	return FT_OK;
}
