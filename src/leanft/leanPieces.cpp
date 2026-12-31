#include "checkHooks.h"
#include "hookProgram.h"
#include "leanAgent.h"
#include "leanPiece.h"
#include "projectCheck.h"

#include <algorithm>

namespace {
	const std::string FT_SERVER = "mcp__ftmcp";
	const Strings FILE_TOOLS = {"Bash", "Read", "Grep", "Glob", "Edit", "Write", "NotebookEdit"};

	// A tool the person asked for with --tools is not denied.
	Strings deniedTools(const leanChoices& choices) {
		Strings tools;
		for(const std::string& tool : FILE_TOOLS) {
			if(!text::isOneOf(tool, choices.tools)) tools.push_back(tool);
		}
		return tools;
	}

	// The command line that runs the hook with the check that was chosen.
	std::string commandOf(const hook& hook, const leanChoices& choices) {
		std::string words = "hook " + hook.name();
		if(choices.isSandboxed) words += " " + leanHooks::SANDBOX;
		return hookProgram::command(words + " " + text::shellQuoted(choices.check));
	}

	std::string missingIn(const std::string& command) {
		const hookUse use = leanHooks::useIn(command);
		if(!use.runsOne) return "";
		return calledProgram::missing(use.programs.front());
	}

	std::string adviceToRenew(const std::string& piece) {
		return "leanft on " + piece + " names this program";
	}

	// What such a command runs, or what is wrong with it and how to mend that.
	std::string describedCheck(const std::string& command, const std::string& advice) {
		const std::string missing = missingIn(command);
		if(!missing.empty()) return missing + " is not there; " + advice;
		const Strings words = leanHooks::wordsOf(command);
		const bool isConfined = text::isOneOf(leanHooks::SANDBOX, words);
		const bool isPhp = projectCheck::isPhp(words.back());
		std::string described = words.back();
		long long seconds = projectCheck::MOST_SECONDS;
		if(isPhp) {
			described += " in a project that has one";
			seconds = projectCheck::PHP_SECONDS;
		}
		if(isPhp || isConfined) {
			described += ", in a sandbox, ";
		} else {
			described += ", with your rights, ";
		}
		return described + std::to_string(seconds) + " seconds at most";
	}

	leanAgent sessionAgent(const leanChoices& choices) {
		return {.model = choices.model, .otherTools = choices.tools, .listsOwnTools = choices.isFtOnly,
			.deniedTools = {}, .hooks = {}};
	}

	// It brings along what check, gate and deny do to a whole session.
	leanAgent helperAgent(const leanChoices& choices) {
		leanAgent agent = sessionAgent(choices);
		if(!choices.isFtOnly) agent.deniedTools = deniedTools(choices);
		for(const auto& make : {checkHooks::autoCheck, checkHooks::doneGate}) {
			const std::unique_ptr<hook> hook = make(choices.check, projectCheck::rights::ITS_OWN);
			const hookPlace place = hook->place();
			agent.hooks[place.event].push(claudeSettings::entryOf(place, commandOf(*hook, choices)));
		}
		return agent;
	}

	// The file of the agent, which is one and the same for a session and for a helper.
	std::string describedAgent(const leanInstallation& installation) {
		std::string model = leanAgent::modelOf(*installation.agentFile());
		if(model.empty()) model = "the model of the session";
		std::string tools = "every tool of the session";
		if(installation.hasHelper()) tools = "no built-in file tools";
		if(leanAgent::listsTools(*installation.agentFile())) tools = "only the tools it lists (--ft-only)";
		return installation.agentPath() + ", " + model + ", " + tools;
	}

	class agentPiece : public leanPiece {
	public:
		explicit agentPiece(const std::string& server) : server(server) {}

		std::string name() const override { return leanPieces::AGENT; }
		std::string purpose() const override {
			return "a session runs as the agent lean-ft, whose short prompt has it work through ft";
		}
		Strings options() const override { return {"--model", "--tools", "--ft-only", "--all-tools"}; }

		bool isOn(const leanInstallation& installation) const override {
			return installation.isAgentNamed() && installation.agentFile().has_value();
		}

		std::string detail(const leanInstallation& installation) const override {
			const std::string path = installation.agentPath();
			const bool isNamed = installation.isAgentNamed();
			if(!isNamed && (!installation.agentFile() || installation.hasHelper())) return "";
			if(!isNamed) return path + " is there, but the settings do not name it";
			if(!installation.agentFile()) return "the settings name it, but " + path + " is not there";
			return describedAgent(installation);
		}

		void turnOn(leanInstallation& installation) const override {
			installation.nameAgent();
			leanAgent agent = sessionAgent(installation.choices);
			if(installation.hasHelper()) agent = helperAgent(installation.choices);
			installation.setAgentFile(agent.rendered(server));
		}

		void turnOff(leanInstallation& installation) const override {
			installation.unnameAgent();
			if(!installation.hasHelper()) installation.setAgentFile(std::nullopt);
		}

	private:
		std::string server;
	};

	class helperPiece : public leanPiece {
	public:
		explicit helperPiece(const std::string& server) : server(server) {}

		std::string name() const override { return leanPieces::HELPER; }
		std::string purpose() const override {
			return "Claude can hand coding work to the agent lean-ft, and the session stays as it is";
		}
		bool isOfSession() const override { return false; }
		Strings options() const override {
			return {"--model", "--tools", "--ft-only", "--all-tools", "--check", "--sandbox", "--no-sandbox"};
		}

		bool isOn(const leanInstallation& installation) const override { return installation.hasHelper(); }

		std::string detail(const leanInstallation& installation) const override {
			if(!installation.hasHelper()) return "";
			const std::string command = leanAgent::checkCommandOf(*installation.agentFile());
			return describedAgent(installation) + "; its check: " + describedCheck(command, adviceToRenew(name()));
		}

		void turnOn(leanInstallation& installation) const override {
			installation.setAgentFile(helperAgent(installation.choices).rendered(server));
		}

		void turnOff(leanInstallation& installation) const override {
			if(!installation.hasHelper()) return;
			std::optional<std::string> left;
			if(installation.isAgentNamed()) left = leanAgent::withoutHelper(*installation.agentFile());
			installation.setAgentFile(left);
		}

	private:
		std::string server;
	};

	// Either of the two hooks that run the project's check.
	class checkPiece : public leanPiece {
	public:
		using Maker = std::unique_ptr<hook> (*)(const std::string& given, projectCheck::rights allowed);

		checkPiece(const std::string& name, Maker make, const Strings& known)
			: ownName(name), make(make), known(known) {}

		std::string name() const override { return ownName; }
		std::string purpose() const override { return ownHook("")->purpose(); }
		Strings options() const override { return {"--check", "--sandbox", "--no-sandbox"}; }

		bool isHook() const override { return true; }
		bool isOn(const leanInstallation& installation) const override { return !hookCommand(installation).empty(); }

		std::string detail(const leanInstallation& installation) const override {
			Strings details;
			const std::string plain = plainCommand(installation);
			if(!plain.empty()) details.push_back(describedPlain(plain));
			const std::string shared = sharedCommand(installation);
			if(!shared.empty()) {
				details.push_back(describedCheck(shared, "change it by hand") + "; in a command of yours: " + shared);
			}
			return text::join("; also ", details);
		}

		void turnOn(leanInstallation& installation) const override {
			const std::unique_ptr<hook> hook = ownHook(installation.choices.check);
			installation.settings.putHook(hook->place(), commandOf(*hook, installation.choices), known);
		}

		void turnOff(leanInstallation& installation) const override { installation.settings.takeHook(event(), known); }

		std::string hookCommand(const leanInstallation& installation) const override {
			return installation.settings.hookCommand(event(), known);
		}

		std::string plainCommand(const leanInstallation& installation) const override {
			return installation.settings.plainCommand(event(), known);
		}

		std::string sharedCommand(const leanInstallation& installation) const override {
			return installation.settings.sharedCommand(event(), known);
		}

	private:
		std::string ownName;
		Maker make;
		// The command of this program, then that of the PHP script it replaced.
		Strings known;

		std::string describedPlain(const std::string& command) const {
			const bool isOld = text::contains(command, known[1]);
			if(isOld) return "a hook of an older leanft; leanft on " + ownName + " renews it";
			return describedCheck(command, adviceToRenew(ownName));
		}

		// How it is allowed to run stands in the command, and only matters to the hook that runs.
		std::unique_ptr<hook> ownHook(const std::string& check) const {
			return make(check, projectCheck::rights::ITS_OWN);
		}
		std::string event() const { return ownHook("")->place().event; }
	};

	class allowPiece : public leanPiece {
	public:
		std::string name() const override { return leanPieces::ALLOW; }
		std::string purpose() const override { return "no permission prompt before a call of an ft tool"; }
		Strings options() const override { return {"--tools"}; }

		bool isOn(const leanInstallation& installation) const override {
			return text::isOneOf(FT_SERVER, installation.settings.permissions("allow"));
		}

		std::string detail(const leanInstallation& installation) const override {
			if(!isOn(installation)) return "";
			return text::join(", ", wanted(installation)) + " in permissions.allow";
		}

		void turnOn(leanInstallation& installation) const override {
			installation.permit("allow", wanted(installation));
		}
		void turnOff(leanInstallation& installation) const override { installation.takeOutAll("allow"); }

	private:
		static Strings wanted(const leanInstallation& installation) {
			Strings entries = {FT_SERVER};
			const Strings& others = installation.choices.tools;
			entries.insert(entries.end(), others.begin(), others.end());
			return entries;
		}
	};

	class denyPiece : public leanPiece {
	public:
		std::string name() const override { return leanPieces::DENY; }
		std::string purpose() const override {
			return "the built-in file tools and Bash are denied, so that file work goes through ft";
		}
		Strings options() const override { return {"--tools"}; }

		bool isOn(const leanInstallation& installation) const override {
			const Strings wanted = deniedTools(installation.choices);
			const Strings denied = installation.settings.permissions("deny");
			return !wanted.empty() && std::ranges::all_of(wanted,
				[&](const std::string& tool) { return text::isOneOf(tool, denied); });
		}

		std::string detail(const leanInstallation& installation) const override {
			const Strings wanted = deniedTools(installation.choices);
			if(wanted.empty()) return "nothing is denied, as --tools names every built-in file tool and Bash";
			if(isOn(installation)) return text::join(", ", wanted) + " in permissions.deny";
			const Strings denied = installation.settings.permissions("deny");
			Strings missing;
			for(const std::string& tool : wanted) {
				if(!text::isOneOf(tool, denied)) missing.push_back(tool);
			}
			if(missing.size() == wanted.size()) return "";
			return "only some of them are; not denied: " + text::join(", ", missing);
		}

		void turnOn(leanInstallation& installation) const override {
			installation.takeOut("deny", installation.choices.tools);
			installation.permit("deny", deniedTools(installation.choices));
		}

		void turnOff(leanInstallation& installation) const override { installation.takeOutAll("deny"); }
	};
}

std::vector<std::unique_ptr<leanPiece>> leanPieces::all(const std::string& server) {
	std::vector<std::unique_ptr<leanPiece>> pieces;
	pieces.push_back(std::make_unique<agentPiece>(server));
	pieces.push_back(std::make_unique<checkPiece>(CHECK, checkHooks::autoCheck, leanHooks::AUTO_CHECK));
	pieces.push_back(std::make_unique<checkPiece>(GATE, checkHooks::doneGate, leanHooks::DONE_GATE));
	pieces.push_back(std::make_unique<allowPiece>());
	pieces.push_back(std::make_unique<denyPiece>());
	pieces.push_back(std::make_unique<helperPiece>(server));
	return pieces;
}
