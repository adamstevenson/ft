#pragma once
#include "../hooks/hookChecks.h"
#include "files.h"

#include <algorithm>
#include <string>

// A home of a test's own with a copy of leanft in a folder where nothing else is, as somebody has it who copied the one
// file. The ft-mcp under test is first on PATH.
class leanftHome {
public:
	explicit leanftHome(testCase& test) : test(test), home(test.pathOf("home")), ownProgram(test.pathOf("alone/leanft")) {
		test.makeFolder("home/.claude");
		test.makeFolder("alone");
		const bool isCopied = files::copy(builtPrograms::path("leanft"), ownProgram) && files::setMode(ownProgram, 0755);
		if(!isCopied) test.stop("cannot copy leanft: " + files::lastProblem());
		testEnvironment::set("HOME", home);
		testEnvironment::set("PATH", builtPrograms::folder() + ":" + process::environmentValue("PATH"));
		testEnvironment::unset("CLAUDE_CONFIG_DIR");
	}

	const std::string& folder() const { return home; }
	const std::string& program() const { return ownProgram; }

	struct answer {
		int exit;
		// All it printed, without the last line end.
		std::string said;

		bool hasAll(const Strings& parts) const {
			return std::ranges::all_of(parts, [&](const std::string& part) { return text::contains(said, part); });
		}
	};

	answer run(const Strings& arguments) const {
		Strings command = arguments;
		command.insert(command.begin(), ownProgram);
		const programAnswer ran = programAnswer::of(command);
		return {ran.exit, text::trimRight(ran.all())};
	}

	void write(const std::string& settings) const { test.write("home/.claude/settings.json", settings); }
	std::string settingsText() const { return test.read("home/.claude/settings.json"); }
	Json settings() const { return Json::parse(settingsText()).value; }
	std::string agent() const { return test.read("home/.claude/agents/lean-ft.md"); }
	// What it keeps for itself, null for nothing.
	Json record() const { return Json::parse(test.read("home/.claude/leanft.json")).value; }
	Strings backups() const { return files::matching(home + "/.claude/settings.json.bak-leanft-*"); }
	Strings agentCopies() const { return files::matching(home + "/.claude/agents/lean-ft.md.bak-leanft-*"); }

	// The command of the only hook at an event.
	std::string commandAt(const std::string& event) const {
		const Json settings = this->settings();
		return settings["hooks"][event].at(0)["hooks"].at(0)["command"].text();
	}

	// The names of the pieces status shows as on.
	Strings on() const {
		Strings names;
		const Strings lines = text::split("\n", run({"status"}).said);
		for(const char* name : {"agent", "check", "gate", "allow", "deny", "helper"}) {
			const std::string row = "  [x] " + text::padRight(name, 7);
			const bool isOn = std::ranges::any_of(lines,
				[&](const std::string& line) { return text::startsWith(line, row); });
			if(isOn) names.push_back(name);
		}
		return names;
	}

	// As `claude mcp add` does it.
	void registerServer() const {
		test.write("home/.claude.json", R"({"mcpServers":{"ftmcp":{"type":"stdio","command":"/x/ft-mcp"}}})");
	}

private:
	testCase& test;
	std::string home;
	std::string ownProgram;
};
