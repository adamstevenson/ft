#include "hooksCommand.h"

#include "fail.h"
#include "hookProgram.h"
#include "mcpRegistrations.h"
#include "process.h"

#include <algorithm>

using switchReport::say;

namespace {
	const std::string PROGRAM = "ft-hook";
	// What "on" means without a name. The others hold to one house style, or cost something.
	const Strings FOR_EVERYBODY = {"ftGuard", "searchGuard", "ftNudge"};
	const std::string LINTER = "cleanCodeLint";
	const std::string TURN_GATE = "cleanCodeGate";
	const std::string GATES_COST = "reviewGate and cleanCodeGate ask a model for a review through \"claude -p\", which "
		"costs money or quota each time.";

	Strings commandsOf(const std::string& name) {
		return {PROGRAM + " " + name};
	}

	std::string row(const hook& hook) {
		return text::padRight(hook.name(), 16) + text::padRight(hook.place().event, 13) + hook.purpose();
	}
}

std::string hooksCommand::usage() {
	std::string words = "ft-hook: Claude Code hooks that steer a session to ft and hold code for a review.\n\n"
		"  ft-hook on     [hook...] [--project <folder>] [--dry-run]   puts hooks into Claude Code's settings;\n"
		"                                                              without a name " + text::join(", ", FOR_EVERYBODY)
		+ "\n"
		"  ft-hook off    [hook...] [--project <folder>] [--dry-run]   takes them out; without a name every one\n"
		"  ft-hook status [hook...] [--project <folder>]               exit 0 when those named are on, or any at all\n"
		"  ft-hook <hook>                                              what the settings run, with its JSON on stdin\n"
		"  ft-hook --version, ft-hook --help\n\n"
		"The settings are ~/.claude/settings.json, or with --project <folder>/.claude/settings.json. Every entry of\n"
		"yours stays, and a copy of the file is made before it is written. So does a command of yours that runs a\n"
		"hook and does other work: off names it and exits 1. An entry names this program by its whole path, so do\n"
		"not commit a project's settings that hold one.\n\n"
		"off --calling <program> takes out only the hooks whose command calls that program, and leaves those of another\n"
		"installation; give it once more for each other path of the program. uninstall.sh uses it.\n\n";
	for(const std::unique_ptr<hook>& hook : hookKinds::all()) words += "  " + row(*hook) + "\n";
	return words + "\n" + GATES_COST + "\n";
}

bool hooksCommand::isAsked(const Strings& arguments) {
	return !arguments.empty() && text::isOneOf(arguments[0], {"on", "off", "status"});
}

int hooksCommand::run(const Strings& arguments) {
	const switchCall call = switchCall::of(PROGRAM, arguments, {.valued = {switchCall::CALLING}, .bare = {}});
	hooksCommand command(call);
	command.settings.heedOnly(call.pathsCalled(PROGRAM));
	if(call.action == "on") return command.turnOn();
	if(call.action == "off") return command.turnOff();
	return command.status();
}

hooksCommand::hooksCommand(const switchCall& call)
	: call(call), folder(claudeFolder::of(call.project, PROGRAM)), settings(folder.settings(), PROGRAM),
		hooks(hookKinds::all()) {
	Strings names;
	for(const std::unique_ptr<hook>& hook : hooks) names.push_back(hook->name());
	call.requireNames(PROGRAM, "hook", names);
}

int hooksCommand::turnOn() {
	Strings wanted = call.names;
	if(wanted.empty()) wanted = FOR_EVERYBODY;
	for(const std::unique_ptr<hook>& hook : hooks) {
		if(!text::isOneOf(hook->name(), wanted)) continue;
		settings.putHook(hook->place(), hookProgram::command(hook->name()), commandsOf(hook->name()));
	}
	save("on: " + text::join(", ", namesOn()));
	sayShared(wanted, "is on already in a command of yours, which stays as it is: ");
	sayNotes();
	if(call.names.empty()) sayRest();
	sayPreview();
	return FT_OK;
}

int hooksCommand::turnOff() {
	Strings taken;
	Strings kept;
	for(const std::unique_ptr<hook>& hook : hooks) {
		if(!isMeant(*hook) || !isOn(*hook)) continue;
		const std::string event = hook->place().event;
		const Strings known = commandsOf(hook->name());
		if(!settings.plainCommand(event, known).empty()) taken.push_back(hook->name());
		settings.takeHook(event, known);
		if(isOn(*hook)) kept.push_back(hook->name());
	}
	if(!taken.empty()) {
		save("off: " + text::join(", ", taken));
	} else if(kept.empty()) {
		say(title() + ": off already, nothing to take out");
	} else {
		say(title() + ": nothing is taken out");
	}
	sayShared(kept, "stays on, as this command of yours does more than run it; take it out by hand: ");
	if(call.called.empty()) {
		sayNotes();
	} else {
		sayOthers(kept);
	}
	sayPreview();
	if(!kept.empty()) return FT_ERROR;
	return FT_OK;
}

int hooksCommand::status() const {
	say(title() + ", " + folder.settings() + ":");
	for(const std::unique_ptr<hook>& hook : hooks) {
		if(!isMeant(*hook)) continue;
		say("  " + switchReport::mark(isOn(*hook)) + row(*hook));
		sayMissing(*hook);
	}
	sayNotes();
	const Strings on = namesOn();
	bool holds = !on.empty();
	if(!call.names.empty()) {
		holds = std::ranges::all_of(call.names, [&](const std::string& name) { return text::isOneOf(name, on); });
	}
	if(holds) return FT_OK;
	return FT_ERROR;
}

std::string hooksCommand::title() const {
	return switchReport::title(PROGRAM, folder.scope(), call.isDry);
}

bool hooksCommand::isOn(const hook& hook) const {
	return !settings.hookCommand(hook.place().event, commandsOf(hook.name())).empty();
}

bool hooksCommand::isMeant(const hook& hook) const {
	return call.names.empty() || text::isOneOf(hook.name(), call.names);
}

Strings hooksCommand::namesOn() const {
	Strings on;
	for(const std::unique_ptr<hook>& hook : hooks) {
		if(isOn(*hook)) on.push_back(hook->name());
	}
	return on;
}

void hooksCommand::save(const std::string& outcome) const {
	const bool isWritten = settings.hasChanged() && !call.isDry;
	std::string backup;
	if(isWritten) backup = settings.save();
	say(title() + ": " + outcome);
	if(isWritten) {
		switchReport::saySaved(folder.settings(), backup);
	} else if(!settings.hasChanged()) {
		say("  settings: " + folder.settings() + ", which said so already");
	}
}

void hooksCommand::sayPreview() const {
	if(!call.isDry || !settings.hasChanged()) return;
	say("--- " + folder.settings() + " would become:\n" + settings.text());
}

void hooksCommand::sayShared(const Strings& names, const std::string& outcome) const {
	for(const std::unique_ptr<hook>& hook : hooks) {
		if(!text::isOneOf(hook->name(), names)) continue;
		const std::string command = settings.sharedCommand(hook->place().event, commandsOf(hook->name()));
		if(!command.empty()) say("  " + hook->name() + " " + outcome + command);
	}
}

void hooksCommand::sayOthers(const Strings& kept) {
	settings.heedOnly({});
	for(const std::unique_ptr<hook>& hook : hooks) {
		if(!isMeant(*hook) || text::isOneOf(hook->name(), kept)) continue;
		const std::string command = settings.hookCommand(hook->place().event, commandsOf(hook->name()));
		if(!command.empty()) say("  " + hook->name() + " stays, as this command calls another program: " + command);
	}
}

void hooksCommand::sayMissing(const hook& hook) const {
	const std::string event = hook.place().event;
	const Strings known = commandsOf(hook.name());
	sayMissing(hook, settings.plainCommand(event, known));
	sayMissing(hook, settings.sharedCommand(event, known));
}

// Turning a hook on again mends its entry, but leaves a command of the owner's as it is.
void hooksCommand::sayMissing(const hook& hook, const std::string& command) const {
	const hookUse use = hookUse::of(command, commandsOf(hook.name()));
	if(!use.runsOne) return;
	const std::string missing = calledProgram::missing(use.programs.front());
	if(missing.empty()) return;
	std::string advice = "ft-hook on " + hook.name() + " names this program";
	if(use.doesMore) advice = "change this command of yours by hand: " + command;
	say("      " + missing + " is not there: " + advice);
}

void hooksCommand::sayNotes() const {
	const Strings on = namesOn();
	if(!on.empty() && !mcpRegistrations(folder).has(mcpRegistrations::FT)) {
		say("  note: the server ftmcp is not registered with Claude Code, so a session has no ft tools to be sent to. "
			"Register it: " + mcpRegistrations::commandFor(mcpRegistrations::foundProgram()));
	}
	if(text::isOneOf(TURN_GATE, on) && !text::isOneOf(LINTER, on)) {
		say("  note: " + TURN_GATE + " learns from " + LINTER + " what a turn edited, and holds nothing without it: "
			"ft-hook on " + LINTER);
	}
	if(text::isOneOf(TURN_GATE, on) || text::isOneOf("reviewGate", on)) say("  note: " + GATES_COST);
}

// What a call without a name left off, so that nobody takes the three for all there is.
void hooksCommand::sayRest() const {
	const Strings on = namesOn();
	say("  left as they are, since they hold to one house style or cost something:");
	for(const std::unique_ptr<hook>& hook : hooks) {
		if(!text::isOneOf(hook->name(), FOR_EVERYBODY)) say("    " + switchReport::mark(isOn(*hook)) + row(*hook));
	}
	say("    " + GATES_COST);
	say("    ft-hook on <hook> turns one on.");
}
