#include "leanftCommand.h"

#include "fail.h"
#include "leanNotes.h"
#include "mcpRegistrations.h"
#include "projectCheck.h"
#include "regex.h"
#include "sandbox.h"

#include <algorithm>

using switchReport::say;

namespace {
	const switchCall::ownOptions OPTIONS = {.valued = {"--model", "--check", "--tools", switchCall::CALLING},
		.bare = {"--ft-only", "--all-tools", "--sandbox", "--no-sandbox"}};

	const std::string OPTIONS_HELP =
		"Options of on, which are kept for later calls; an empty value (--model \"\") takes one back:\n"
		"  --check <file or command>  the project's tests: a file in it, or a command line such as \"npm test\" or\n"
		"                             \"make check\". Without it tests.php, in a project that has one. A .php file runs\n"
		"                             in a sandbox of the project for at most 12 seconds; anything else runs with your\n"
		"                             rights for at most 120. The model is shown the lines that tell of a failure.\n"
		"  --sandbox                  the tests run in a sandbox of Linux, whatever their language: they write to the\n"
		"                             project alone, read little else of your home folder, and have no network\n"
		"  --no-sandbox               back from --sandbox\n"
		"  --tools \"mcp__github,...\"  other tools for the agent and for allow, in place of those given before\n"
		"  --model <id>               the model of the agent; without it that of the session\n"
		"  --ft-only                  the agent lists its tools: ToolSearch, those of ft and those of --tools. The\n"
		"                             session has no others, so deny is not needed and stays off. The list is made when\n"
		"                             the agent is turned on: run \"leanft on agent\" again when the ft tools change.\n"
		"  --all-tools                back from --ft-only\n"
		"  --project <folder>         the settings of one project, <folder>/.claude, in place of your own, ~/.claude.\n"
		"                             They name this program by its whole path, so do not commit them.\n"
		"  --dry-run                  shows the files as they would be, and writes nothing\n\n"
		"Every entry of yours in settings.json stays, and a copy of the file is made before it is written.\n"
		"\"leanft off\" takes out what leanft added and nothing else. The options are forgotten when no piece is on.\n"
		"With --calling <program> it takes out only what that program added, and leaves what another installation did;\n"
		"give it once more for each other path of the program. uninstall.sh uses it.\n";

	// The options that change the command of a hook.
	const Strings CHECK_OPTIONS = {"--check", "--sandbox", "--no-sandbox"};

	// It goes into the head of the agent's file, where a space or a line break would mean something else.
	bool canNameModel(const std::string& given) {
		return regex::matches(R"(~^[^\s,]*\z~)", given);
	}

	Strings toolsIn(const std::string& given) {
		Strings tools;
		for(const std::string& part : text::split(",", given)) {
			const std::string tool = text::trim(part);
			if(tool.empty()) continue;
			if(!regex::matches(R"(~^[A-Za-z][\w-]*\*?\z~)", tool)) {
				fail("leanft: \"" + tool + "\" is no name of a tool; --tools takes names with commas between them, "
					"such as mcp__github or WebFetch", FT_NO_MATCH);
			}
			tools.push_back(tool);
		}
		return tools;
	}

	std::string reasonToStay(const leanPiece& piece, const leanInstallation& installation) {
		const std::string command = piece.sharedCommand(installation);
		if(command.empty()) return "stays: its permissions were not added by leanft";
		return "stays on, as this command of yours does more than run it; take it out by hand: " + command;
	}
}

std::string leanftCommand::usage() {
	std::string words = "leanft: makes Claude Code do its file work through ft, as a whole or piece by piece.\n\n"
		"  leanft on     [piece...] [options]                turns pieces on; without a name all but helper\n"
		"  leanft off    [piece...] [--project] [--dry-run]  turns them off again\n"
		"  leanft status [piece...] [--project]              exit 0 when those named are on, or any at all\n"
		"  leanft install, leanft uninstall                  other names for on and off\n"
		"  leanft hook autoCheck|doneGate [--sandbox] <check>    what the settings run\n"
		"  leanft --version, leanft --help\n\n"
		"The pieces:\n";
	for(const std::unique_ptr<leanPiece>& piece : leanPieces::all("")) {
		words += "  " + text::padRight(piece->name(), 7) + piece->purpose() + "\n";
	}
	return words + "\n" + OPTIONS_HELP;
}

int leanftCommand::run(const Strings& arguments) {
	const std::string& action = arguments.front();
	const bool isOn = text::isOneOf(action, {"on", "install"});
	const bool isOff = text::isOneOf(action, {"off", "uninstall"});
	if(!isOn && !isOff && action != "status") {
		fail("leanft: \"" + action + "\" is none of on, off and status; leanft --help says how to call it", FT_NO_MATCH);
	}
	const switchCall call = switchCall::of("leanft", arguments, OPTIONS);
	if(!isOn && !call.options.keys().empty()) {
		fail("leanft: " + call.options.keys().front() + " belongs to \"leanft on\"", FT_NO_MATCH);
	}
	const Strings paths = call.pathsCalled("leanft");
	leanftCommand command(call);
	command.installation.settings.heedOnly(paths);
	if(isOn) return command.turnOn();
	if(isOff) return command.turnOff();
	return command.status();
}

leanftCommand::leanftCommand(const switchCall& call)
	: call(call), server(mcpRegistrations::foundProgram()), pieces(leanPieces::all(server)),
		installation(claudeFolder::of(call.project, "leanft")) {
	Strings names;
	for(const std::unique_ptr<leanPiece>& piece : pieces) names.push_back(piece->name());
	call.requireNames("leanft", "piece", names);
}

int leanftCommand::turnOn() {
	// Asked before the options change, by which allow and deny tell whether they are on.
	const Strings onBefore = piecesOn();
	const leanChoices before = installation.choices;
	choose();
	// An agent that lists its tools has no built-in ones to deny.
	const bool isWithoutDeny = call.names.empty() && installation.choices.isFtOnly;
	Strings asked;
	for(const std::unique_ptr<leanPiece>& piece : pieces) {
		if(isWithoutDeny && piece->name() == leanPieces::DENY) {
			piece->turnOff(installation);
		} else if(isToBeOn(*piece, onBefore)) {
			piece->turnOn(installation);
			asked.push_back(piece->name());
		}
	}
	if(isCheckRefused(asked)) {
		installation.choices.check = before.check;
		installation.choices.isSandboxed = before.isSandboxed;
	}
	sayTurnedOn(asked);
	save();
	sayNotes();
	return FT_OK;
}

int leanftCommand::turnOff() {
	const std::string writer = otherWriter();
	const bool isRecordOwn = writer.empty();
	const offOutcome outcome = turnPiecesOff(!isRecordOwn);
	const bool isNoneOn = piecesOn().empty();
	if(!isRecordOwn) {
		installation.leaveRecord();
	} else if(call.names.empty() || (isNoneOn && !installation.holdsAdditions())) {
		installation.forget();
	} else if(isNoneOn) {
		installation.choices = {};
	}
	if(!installation.hasChanged()) {
		say(title() + ": nothing to turn off");
	} else if(outcome.turned.empty()) {
		say(title() + ": what was left of it goes");
	} else {
		say(title() + ": off: " + text::join(", ", outcome.turned));
	}
	for(const std::string& line : outcome.kept) say(line);
	for(const std::string& line : othersKept(writer)) say(line);
	save();
	if(!call.names.empty()) sayNotes();
	if(outcome.isEachOff) return FT_OK;
	return FT_ERROR;
}

leanftCommand::offOutcome leanftCommand::turnPiecesOff(bool isHooksOnly) {
	offOutcome outcome;
	for(const std::unique_ptr<leanPiece>& piece : pieces) {
		if(!isNamed(*piece) || (isHooksOnly && !piece->isHook())) continue;
		const bool wasOn = piece->isOn(installation);
		const std::string before = installation.settings.text();
		piece->turnOff(installation);
		const bool isOn = piece->isOn(installation);
		const bool isEntryGone = piece->isHook() && installation.settings.text() != before;
		if(wasOn && (!isOn || isEntryGone)) outcome.turned.push_back(piece->name());
		if(!isOn) continue;
		outcome.kept.push_back("  " + piece->name() + " " + reasonToStay(*piece, installation));
		if(!piece->sharedCommand(installation).empty()) outcome.isEachOff = false;
	}
	return outcome;
}

std::string leanftCommand::otherWriter() const {
	const Strings paths = call.pathsCalled("leanft");
	const std::string writer = installation.writer();
	if(paths.empty() || writer.empty() || calledProgram::isOf(writer, paths)) return "";
	return writer;
}

Strings leanftCommand::othersKept(const std::string& writer) {
	Strings lines;
	if(call.called.empty()) return lines;
	if(!writer.empty()) lines.push_back("  what else leanft added stays, as another program did that: " + writer);
	Strings own;
	for(const std::unique_ptr<leanPiece>& piece : pieces) own.push_back(piece->sharedCommand(installation));
	installation.settings.heedOnly({});
	for(const std::unique_ptr<leanPiece>& piece : pieces) {
		const std::string command = piece->hookCommand(installation);
		if(!isNamed(*piece) || command.empty() || text::isOneOf(command, own)) continue;
		lines.push_back("  " + piece->name() + " stays, as this command calls another program: " + command);
	}
	return lines;
}

int leanftCommand::status() const {
	say(title() + ", " + installation.folder.settings() + ":");
	bool isEachOn = true;
	bool isAnyOn = false;
	for(const std::unique_ptr<leanPiece>& piece : pieces) {
		if(!isNamed(*piece)) continue;
		sayPiece(*piece);
		if(piece->isOn(installation)) {
			isAnyOn = true;
		} else {
			isEachOn = false;
		}
	}
	const mcpRegistrations servers(installation.folder);
	const bool isRegistered = servers.has(mcpRegistrations::FT);
	std::string how = "the MCP server ftmcp, which has the ft tools: " + mcpRegistrations::commandFor(server);
	if(isRegistered) how = "the MCP server ftmcp is registered (" + servers.transport(mcpRegistrations::FT) + ")";
	say("  " + switchReport::mark(isRegistered) + how);
	sayNotes();
	if(isEachOn || (call.names.empty() && isAnyOn)) return FT_OK;
	return FT_ERROR;
}

Strings leanftCommand::piecesOn() const {
	Strings names;
	for(const std::unique_ptr<leanPiece>& piece : pieces) {
		if(piece->isOn(installation)) names.push_back(piece->name());
	}
	return names;
}

void leanftCommand::choose() {
	leanChoices& choices = installation.choices;
	if(call.options.has("--model")) {
		choices.model = call.options.get("--model");
		if(!canNameModel(choices.model)) fail("leanft: \"" + choices.model + "\" is no name of a model", FT_NO_MATCH);
	}
	if(call.options.has("--check")) {
		choices.check = text::trim(call.options.get("--check"));
		if(choices.check.empty()) choices.check = projectCheck::DEFAULT;
	}
	if(call.options.has("--tools")) chooseTools(call.options.get("--tools"));
	if(call.options.has("--ft-only")) choices.isFtOnly = true;
	if(call.options.has("--all-tools")) choices.isFtOnly = false;
	if(call.options.has("--sandbox")) choices.isSandboxed = true;
	if(call.options.has("--no-sandbox")) choices.isSandboxed = false;
	const std::string missing = sandbox::missing();
	if(call.options.has("--sandbox") && !missing.empty()) fail("leanft: --sandbox: " + missing);
}

void leanftCommand::chooseTools(const std::string& given) {
	const Strings tools = toolsIn(given);
	Strings dropped;
	for(const std::string& tool : installation.choices.tools) {
		if(!text::isOneOf(tool, tools)) dropped.push_back(tool);
	}
	installation.takeOut("allow", dropped);
	installation.choices.tools = tools;
}

bool leanftCommand::isNamed(const leanPiece& piece) const {
	return call.names.empty() || text::isOneOf(piece.name(), call.names);
}

bool leanftCommand::isToBeOn(const leanPiece& piece, const Strings& onBefore) const {
	const bool isMeant = isNamed(piece) && (piece.isOfSession() || !call.names.empty());
	return isMeant || (text::isOneOf(piece.name(), onBefore) && isFollowing(piece));
}

// A piece that is on already follows an option it has, whichever piece the call names.
bool leanftCommand::isFollowing(const leanPiece& piece) const {
	const Strings own = piece.options();
	return std::ranges::any_of(call.options.keys(),
		[&](const std::string& option) { return text::isOneOf(option, own); });
}

bool leanftCommand::isCheckRefused(const Strings& asked) const {
	bool isRefused = false;
	for(const std::unique_ptr<leanPiece>& piece : pieces) {
		if(!text::isOneOf(piece->name(), asked) || !text::isOneOf("--check", piece->options())) continue;
		const bool isTaken = piece->sharedCommand(installation).empty() || !piece->plainCommand(installation).empty();
		if(isTaken) return false;
		isRefused = true;
	}
	return isRefused;
}

std::string leanftCommand::sharedNote(const leanPiece& piece) const {
	Strings given;
	for(const std::string& option : call.options.keys()) {
		if(text::isOneOf(option, CHECK_OPTIONS)) given.push_back(option);
	}
	std::string note = "  " + piece.name() + " is on in a command of yours, which stays as it is";
	if(!given.empty()) note += ", so " + text::join(", ", given) + " was not applied to it";
	return note + ": " + piece.sharedCommand(installation);
}

std::string leanftCommand::title() const {
	return switchReport::title("leanft", installation.folder.scope(), call.isDry);
}

void leanftCommand::sayPiece(const leanPiece& piece) const {
	say("  " + switchReport::mark(piece.isOn(installation)) + text::padRight(piece.name(), 7) + piece.purpose());
	const std::string detail = piece.detail(installation);
	if(!detail.empty()) say("             " + detail);
}

// With --tools for all of them there is no tool to deny, so a piece that was asked for can still be off.
void leanftCommand::sayTurnedOn(const Strings& asked) const {
	Strings turned;
	Strings details;
	for(const std::unique_ptr<leanPiece>& piece : pieces) {
		if(!text::isOneOf(piece->name(), asked)) continue;
		if(piece->isOn(installation)) turned.push_back(piece->name());
		const bool isShared = !piece->sharedCommand(installation).empty();
		if(!isShared || !piece->plainCommand(installation).empty()) {
			details.push_back("  " + piece->name() + ": " + piece->detail(installation));
		}
		if(isShared) details.push_back(sharedNote(*piece));
	}
	if(turned.empty()) {
		say(title() + ": nothing is turned on");
	} else {
		say(title() + ": on: " + text::join(", ", turned));
	}
	for(const std::string& detail : details) say(detail);
}

void leanftCommand::sayNotes() const {
	for(const std::string& note : leanNotes::on(installation, pieces, server)) say("  note: " + note);
}

void leanftCommand::save() const {
	const bool isAgentWritten = installation.hasAgentFileChanged();
	const std::string settings = installation.folder.settings();
	if(call.isDry) {
		if(isAgentWritten && installation.agentFile()) {
			say("--- " + installation.agentPath() + " would be:\n" + *installation.agentFile());
		} else if(isAgentWritten) {
			say("--- " + installation.agentPath() + " would be removed");
		}
		if(installation.losesOwnAgentText()) {
			say("--- a copy of " + installation.agentPath() + " would be made, as it is not as leanft wrote it");
		}
		if(!installation.settings.hasChanged()) return;
		say("--- " + settings + " would become:\n" + installation.settings.text());
		return;
	}
	const leanInstallation::copies made = installation.save();
	if(isAgentWritten && !installation.agentFile()) say("  removed: " + installation.agentPath());
	if(!made.agent.empty()) say("  the agent's file was not as leanft wrote it, so a copy is kept: " + made.agent);
	if(installation.settings.hasChanged()) switchReport::saySaved(settings, made.settings);
}
