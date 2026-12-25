#include "hookCall.h"

#include "files.h"
#include "process.h"
#include "regex.h"

#include <algorithm>

namespace {
	void answer(const Json& reply) {
		console::out(reply.encoded({.bareSlashes = true, .bareUnicode = true, .replacesInvalid = true}).value_or(""));
	}

	void answerFor(const std::string& event, Json fields) {
		Json output = Json::object({{"hookEventName", event}});
		answer(Json::object({{"hookSpecificOutput", output.with(fields)}}));
	}

	std::string fileNamePart(const Json& id) {
		return regex::replace("~[^A-Za-z0-9_-]~", "", id.textView());
	}

	// The path without symlinks, . and .., as far as it is there.
	std::string located(const std::string& path) {
		std::string there = path;
		std::string missing;
		while(!files::resolved(there) && files::folderOf(there) != there) {
			missing = "/" + files::nameOf(there) + missing;
			there = files::folderOf(there);
		}
		const std::string found = files::resolved(there).value_or(there);
		if(found == "/" && !missing.empty()) return missing;
		return found + missing;
	}

	// It comes as a list of blocks, as such a list under "content", or as text.
	std::string responseText(const Json& response) {
		const Json* held = &response;
		while(held->has("content")) held = &(*held)["content"];
		if(held->isText()) return held->text();
		return held->at(0)["text"].text();
	}
}

std::string hookCall::shellCommand() const {
	if(tool() != "Bash") return "";
	return std::string(input()["command"].textView());
}

std::string hookCall::session() const {
	return fileNamePart(payload["session_id"]);
}

std::string hookCall::helper() const {
	return fileNamePart(payload["agent_id"]);
}

bool hookCall::isAwaitingHelper() const {
	return helper().empty() && std::ranges::any_of(payload["background_tasks"].items(),
		[](const Json& task) { return task["type"].textView() == "subagent"; });
}

std::string hookCall::folder() const {
	const std::string given(payload["cwd"].textView());
	if(given.empty()) return files::currentFolder();
	return given;
}

bool hookCall::isBelowFolder(const std::string& path) const {
	return files::isInside(located(path), located(folder()));
}

bool hookCall::isEdit() const {
	return text::isOneOf(tool(), {"mcp__ftmcp__ft_batch", "mcp__ftmcp__ft_write"});
}

bool hookCall::isReplacement() const {
	return tool() == "mcp__ftmcp__ft_replace";
}

std::string hookCall::placed(const std::string& path) const {
	const std::string base(input()["base"].textView());
	std::string whole = path;
	if(!base.empty() && !text::startsWith(path, "/")) whole = text::trimRight(base, "/") + "/" + path;
	const std::string place = located(whole);
	if(files::extensionOf(place) == files::extensionOf(whole)) return place;
	return located(files::folderOf(whole)) + "/" + files::nameOf(whole);
}

// ft_write begins a refusal with "ft: ", and ft_replace every answer.
bool hookCall::wroteNothing() const {
	const Json& response = payload["tool_response"];
	if(response.isNull()) return false;
	if(response["is_error"].truthy()) return true;
	if(isReplacement()) return !regex::matches(R"(~^ft: \d+ replacement~)", responseText(response));
	const Json batch = report();
	if(batch.isObject()) return !batch["written"].truthy() || batch["dry"].truthy();
	return text::startsWith(responseText(response), "ft: ");
}

Strings hookCall::refusedFiles() const {
	const Json batch = report();
	Strings refused;
	for(const Json& file : batch["failed"].items()) refused.push_back(placed(file["file"].text()));
	return refused;
}

// It is one line of JSON, and lines with notes may stand before and after it.
Json hookCall::report() const {
	for(const std::string& line : text::split("\n", responseText(payload["tool_response"]))) {
		if(!text::startsWith(line, "{")) continue;
		const Json answer = Json::parse(line).value;
		if(answer.has("status")) return answer;
	}
	return {};
}

void hookCall::deny(const std::string& reason) {
	answerFor("PreToolUse", Json::object({{"permissionDecision", "deny"}, {"permissionDecisionReason", reason}}));
}

void hookCall::addContext(const std::string& context) {
	answerFor("PostToolUse", Json::object({{"additionalContext", context}}));
}

void hookCall::holdTurn(const std::string& reason) {
	answer(Json::object({{"decision", "block"}, {"reason", reason}}));
}
