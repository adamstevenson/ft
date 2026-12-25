#include "leanNotes.h"

#include "confinedCheck.h"
#include "hookSettings.h"
#include "leanAgent.h"
#include "mcpRegistrations.h"
#include "projectCheck.h"
#include "sandbox.h"

namespace {
	// Which pieces are on.
	struct piecesOn {
		bool agent;
		bool check;
		bool gate;
		bool allow;
		bool deny;
		bool helper;

		bool isAny() const { return agent || check || gate || allow || deny || helper; }
	};

	piecesOn onIn(const leanInstallation& installation, const std::vector<std::unique_ptr<leanPiece>>& pieces) {
		Strings names;
		for(const std::unique_ptr<leanPiece>& piece : pieces) {
			if(piece->isOn(installation)) names.push_back(piece->name());
		}
		const auto isOn = [&](const char* name) { return text::isOneOf(name, names); };
		return {.agent = isOn(leanPieces::AGENT), .check = isOn(leanPieces::CHECK), .gate = isOn(leanPieces::GATE),
			.allow = isOn(leanPieces::ALLOW), .deny = isOn(leanPieces::DENY),
			.helper = isOn(leanPieces::HELPER)};
	}

	bool canEdit() {
		const Strings off = hookSettings::toolsOff();
		return !text::isOneOf("batch", off) || !text::isOneOf("write", off) || !text::isOneOf("replace", off);
	}

	// The pieces that lean on each other.
	Strings onCompany(const piecesOn& on, bool isFtOnly) {
		Strings notes;
		if(on.deny && !on.allow) {
			notes.push_back("deny without allow: Claude Code asks you before each call of an ft tool, unless you allow "
				"them");
		}
		if(on.helper && !on.allow && !on.deny) {
			notes.push_back("helper without allow: Claude Code asks you before each call of an ft tool by the helper, "
				"unless you allow them");
		}
		const bool isShared = on.agent && on.helper;
		if(isShared && !(on.check && on.gate && (on.deny || isFtOnly))) {
			notes.push_back("agent with helper: both are one file, so a session too runs the tests and has no built-in "
				"file tools, even with check, gate or deny off");
		}
		if(on.agent && !on.deny && !isFtOnly && !isShared) {
			notes.push_back("agent without deny: the prompt asks for ft, but the built-in file tools and Bash still "
				"work");
		}
		if(on.check && !on.deny && !isFtOnly && !isShared) {
			notes.push_back("check without deny: an edit by a built-in tool or by Bash is not followed by the check");
		}
		if(on.gate && !on.check) {
			notes.push_back("gate without check: the model hears of a failure only when it wants to end its turn, and "
				"the turn is held even when all it edited lies outside the project");
		}
		return notes;
	}

	Strings onTheCheck(const leanInstallation& installation) {
		const std::string& check = installation.choices.check;
		const std::string& project = installation.folder.project;
		Strings notes;
		if(!projectCheck::isPhp(check) && !installation.choices.isSandboxed) {
			std::string where = " in every project you open; --project <folder> keeps it to one";
			if(!project.empty()) where = " in this project";
			notes.push_back("the check \"" + check + "\" runs with your rights and in no sandbox," + where);
		}
		if(installation.choices.isSandboxed) {
			for(const std::string& gap : sandbox::gaps()) notes.push_back("the sandbox of the check: " + gap);
		}
		if(project.empty()) return notes;
		const projectCheck own(project, check);
		if(!own.exists()) notes.push_back(project + " has no " + check + ", so nothing is run until it has");
		if(!own.obstacle().empty()) {
			notes.push_back("the check cannot run: " + own.obstacle() + ". Make it so, or give a command line, as in "
				"--check \"npm test\"");
		}
		if(!installation.choices.isSandboxed) return notes;
		const std::string obstacle = confinedCheck::obstacle(project);
		if(!obstacle.empty()) notes.push_back("the check does not run in a sandbox here: " + obstacle);
		return notes;
	}
}

Strings leanNotes::on(const leanInstallation& installation, const std::vector<std::unique_ptr<leanPiece>>& pieces,
	const std::string& server) {
	const piecesOn on = onIn(installation, pieces);
	if(!on.isAny()) return {};
	Strings notes;
	if(!mcpRegistrations(installation.folder).has(mcpRegistrations::FT)) {
		std::string missing = "the server ftmcp is not registered with Claude Code, so a session has no ft tools";
		if(on.deny) missing += ", and with deny on no file tools at all";
		notes.push_back(missing + ". Register it: " + mcpRegistrations::commandFor(server));
	}
	const Strings company = onCompany(on, leanAgent::listsTools(installation.agentFile().value_or("")));
	notes.insert(notes.end(), company.begin(), company.end());
	if(on.deny && !canEdit()) {
		notes.push_back("deny while the editing tools of ft are off: a session cannot change a file. "
			"\"ft tools\" shows them");
	}
	if(on.check || on.gate || on.helper) {
		const Strings ofCheck = onTheCheck(installation);
		notes.insert(notes.end(), ofCheck.begin(), ofCheck.end());
	}
	if(on.allow && !installation.folder.project.empty()) {
		notes.push_back("Claude Code heeds the allow entries of a project only once you have trusted its folder in a "
			"session");
	}
	if(on.helper && !installation.folder.project.empty()) {
		notes.push_back("Claude Code runs the hooks of a project's agent file, and so the tests of the helper, only "
			"once you have trusted its folder in a session");
	}
	return notes;
}
