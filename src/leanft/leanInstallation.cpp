#include "leanInstallation.h"

#include "fail.h"
#include "files.h"
#include "hash.h"
#include "leanAgent.h"
#include "process.h"
#include "projectCheck.h"

#include <algorithm>
#include <utility>

namespace {
	const std::string AGENT_BEFORE = "agent_before";
	// Of the agent's file as leanft wrote it.
	const std::string AGENT_HASH = "agent_hash";

	[[noreturn]] void refuse(const std::string& path, const std::string& reason) {
		fail("leanft: " + path + " cannot be read (" + reason + "), so nothing is changed; mend it or delete it");
	}

	// Nothing for a file that is not there. One that cannot be read is refused: taken for none, it would be lost.
	std::optional<std::string> contentOf(const std::string& path) {
		if(!files::linkStatus(path)) return std::nullopt;
		std::optional<std::string> content = files::read(path);
		if(!content) refuse(path, files::lastProblem());
		return content;
	}

	Json recordIn(const std::string& path) {
		const std::optional<std::string> content = contentOf(path);
		if(!content) return {};
		Json record = Json::parse(*content).value;
		if(!record.isObject()) refuse(path, "it is no JSON object");
		return record;
	}

	std::string addedKey(const std::string& kind) {
		return kind + "_added";
	}

	// The hook that runs the check of an installation without a record: one of the session, or else of the helper.
	std::string checkCommandIn(const claudeSettings& settings, const std::string& agentFile) {
		std::string command = settings.hookCommand("PostToolUse", leanHooks::AUTO_CHECK);
		if(command.empty()) command = settings.hookCommand("Stop", leanHooks::DONE_GATE);
		if(!command.empty()) return command;
		command = leanAgent::checkCommandOf(agentFile);
		// Somebody may have given the agent a hook of their own.
		if(!text::contains(command, leanHooks::AUTO_CHECK.front())) return "";
		return command;
	}

	leanChoices choicesIn(const Json& record, const std::string& checkCommand, const std::string& agentFile) {
		const Strings checkWords = leanHooks::wordsOf(checkCommand);
		leanChoices choices;
		choices.model = record["model"].text();
		choices.check = record["check"].text();
		if(choices.check.empty()) choices.check = checkWords.back();
		choices.tools = record["tools"].texts();
		choices.isFtOnly = leanAgent::listsTools(agentFile);
		if(record.has("ft_only")) choices.isFtOnly = record["ft_only"].truthy();
		choices.isSandboxed = record["sandbox"].truthy() || text::isOneOf(leanHooks::SANDBOX, checkWords);
		return choices;
	}

	void write(const std::string& path, const std::string& content) {
		const std::string folder = files::folderOf(path);
		if(!files::isFolder(folder) && !files::makeFolder(folder, 0777, true)) {
			fail("leanft: cannot make " + folder + ": " + files::lastProblem());
		}
		if(!files::write(path, content)) fail("leanft: cannot write " + path + ": " + files::lastProblem());
	}

	void remove(const std::string& path) {
		if(!files::linkStatus(path) || files::removeFile(path)) return;
		fail("leanft: cannot remove " + path + ": " + files::lastProblem());
	}
}

hookUse leanHooks::useIn(const std::string& command) {
	Strings known = AUTO_CHECK;
	known.insert(known.end(), DONE_GATE.begin(), DONE_GATE.end());
	return hookUse::of(command, known);
}

Strings leanHooks::wordsOf(const std::string& command) {
	const Strings words = useIn(command).words;
	if(words.size() < 3) return {projectCheck::DEFAULT};
	return words;
}

leanInstallation::leanInstallation(const claudeFolder& folder)
	: folder(folder), settings(folder.settings(), "leanft"), agentText(contentOf(agentPath())),
		agentTextBefore(agentText), record(recordIn(recordPath())), recordBefore(record),
		checkCommandBefore(checkCommandIn(settings, agentText.value_or(""))) {
	choices = choicesIn(std::as_const(record), checkCommandBefore, agentText.value_or(""));
}

bool leanInstallation::hasHelper() const {
	return agentText && !leanAgent::hooksOf(*agentText).isNull();
}

void leanInstallation::setAgentFile(const std::optional<std::string>& text) {
	agentText = text;
	record.fields().erase(AGENT_HASH);
	if(text) record[AGENT_HASH] = hash::ofText(*text, "sha256");
}

void leanInstallation::nameAgent() {
	if(isAgentNamed()) return;
	const std::string before = settings.agent();
	record.fields().erase(AGENT_BEFORE);
	if(!before.empty()) record[AGENT_BEFORE] = before;
	settings.setAgent(AGENT);
}

void leanInstallation::unnameAgent() {
	if(isAgentNamed()) settings.setAgent(std::as_const(record)[AGENT_BEFORE].text());
	record.fields().erase(AGENT_BEFORE);
}

void leanInstallation::permit(const std::string& kind, const Strings& entries) {
	for(const std::string& entry : settings.addPermissions(kind, entries)) {
		if(!text::isOneOf(entry, std::as_const(record)[addedKey(kind)].texts())) record[addedKey(kind)].push(entry);
	}
}

void leanInstallation::takeOut(const std::string& kind, const Strings& entries) {
	Strings kept;
	Strings taken;
	for(const std::string& entry : std::as_const(record)[addedKey(kind)].texts()) {
		if(text::isOneOf(entry, entries)) {
			taken.push_back(entry);
		} else {
			kept.push_back(entry);
		}
	}
	if(taken.empty()) return;
	settings.takePermissions(kind, taken);
	record[addedKey(kind)] = kept;
}

void leanInstallation::takeOutAll(const std::string& kind) {
	takeOut(kind, std::as_const(record)[addedKey(kind)].texts());
}

bool leanInstallation::holdsAdditions() const {
	if(record.has(AGENT_HASH) || record.has(AGENT_BEFORE)) return true;
	return std::ranges::any_of(Strings{"allow", "deny"},
		[&](const std::string& kind) { return record[addedKey(kind)].size() > 0; });
}

std::string leanInstallation::writer() const {
	const Strings called = leanHooks::useIn(leanAgent::checkCommandOf(agentTextBefore.value_or(""))).programs;
	if(!called.empty()) return called.front();
	if(recordBefore.has("program")) return recordBefore["program"].text();
	const Strings calledByHook = leanHooks::useIn(checkCommandBefore).programs;
	if(calledByHook.empty()) return "";
	return calledByHook.front();
}

void leanInstallation::forget() {
	isForgotten = true;
}

void leanInstallation::leaveRecord() {
	isRecordLeft = true;
}

bool leanInstallation::hasChanged() const {
	return settings.hasChanged() || hasAgentFileChanged();
}

bool leanInstallation::losesOwnAgentText() const {
	if(!agentTextBefore || !hasAgentFileChanged()) return false;
	return recordBefore[AGENT_HASH].text() != hash::ofText(*agentTextBefore, "sha256");
}

Json leanInstallation::wholeRecord() const {
	return record.with(Json::object({{"model", choices.model}, {"check", choices.check}, {"tools", choices.tools},
		{"ft_only", choices.isFtOnly}, {"sandbox", choices.isSandboxed},
		{"program", process::ownPath()}}));
}

// The settings never name an agent whose file is not there, nor hold a permission the record does not know of.
leanInstallation::copies leanInstallation::save() const {
	copies made;
	if(losesOwnAgentText()) made.agent = claudeSettings::copyOf(agentPath(), "leanft");
	if(agentText && hasAgentFileChanged()) write(agentPath(), *agentText);
	const Json whole = wholeRecord();
	const bool isRecordDue = !isForgotten && !isRecordLeft;
	if(isRecordDue && whole != recordBefore) write(recordPath(), whole.plain() + "\n");
	if(settings.hasChanged()) made.settings = settings.save();
	if(!agentText) remove(agentPath());
	if(isForgotten) remove(recordPath());
	return made;
}
