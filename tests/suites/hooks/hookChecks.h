#pragma once
#include "json.h"
#include "orderedMap.h"
#include "process.h"
#include "programAnswer.h"
#include "testCase.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Runs the hooks of a program: each is handed a payload as Claude Code sends it, and what it answers is read back. The
// test gets a home, a temporary folder and a project of its own, and its PATH starts with a `claude` that answers what
// reviewerSays() gave it, so that no hook can reach the real one and spend a model call. leanft's tests use it too.
class hookChecks {
public:
	using variables = std::vector<std::pair<std::string, std::optional<std::string>>>;

	// The program and the arguments that stand before a hook's name.
	hookChecks(testCase& test, const Strings& command)
		: test(test), command(command), home(test.pathOf("home")), project(test.pathOf("project")) {
		for(const char* folder : {"home/.claude", "temporary", "project", "reviewer"}) test.makeFolder(folder);
		test.write("programs/claude", REVIEWER, 0755);
		testEnvironment::set("PATH", test.pathOf("programs") + ":" + process::environmentValue("PATH"));
		testEnvironment::set("HOME", home);
		testEnvironment::set("TMPDIR", test.pathOf("temporary"));
		testEnvironment::set("REVIEW_GATE", "");
		for(const char* moved : {"CLAUDE_CONFIG_DIR", "XDG_CONFIG_HOME", "FT_CONFIG"}) testEnvironment::unset(moved);
		testEnvironment::set("FAKE_LOG", test.pathOf("reviewer"));
		reviewerSays("");
	}

	const std::string& homeFolder() const { return home; }
	const std::string& projectFolder() const { return project; }

	// What the hook prints: null for nothing, and a text that tells of it when it fails or prints no JSON.
	Json answerTo(const Strings& hook, const Json& payload, const variables& changes = {}) const {
		return answerToText(hook, textOf(payload), changes);
	}

	Json answerToText(const Strings& hook, const std::string& input, const variables& changes = {}) const {
		const programAnswer answer = run(hook, input, changes);
		if(answer.exit != 0) return "exit " + std::to_string(answer.exit) + ": " + answer.errors;
		if(answer.output.empty()) return nullptr;
		const Json::Parsed parsed = Json::parse(answer.output);
		if(!parsed.isValid()) return "no JSON: " + answer.output;
		return parsed.value;
	}

	// What it writes on stderr.
	std::string complaintOn(const Strings& hook, const Json& payload, const variables& changes = {}) const {
		return run(hook, textOf(payload), changes).errors;
	}

	std::string complaintOnText(const Strings& hook, const std::string& input) const {
		return run(hook, input, {}).errors;
	}

	void denies(const std::string& label, const Strings& hook, const Json& payload, const std::string& words) const {
		const Json answer = answerTo(hook, payload);
		const Json output = answer["hookSpecificOutput"];
		const bool isDenied = output["permissionDecision"] == "deny" && output["hookEventName"] == "PreToolUse";
		test.check(label, isDenied && text::contains(output["permissionDecisionReason"].text(), words), answer.plain());
	}

	void says(const std::string& label, const Strings& hook, const Json& payload, const std::string& words) const {
		const Json answer = answerTo(hook, payload);
		const Json output = answer["hookSpecificOutput"];
		const bool isSaid = output["hookEventName"] == "PostToolUse";
		test.check(label, isSaid && text::contains(output["additionalContext"].text(), words), answer.plain());
	}

	void holds(const std::string& label, const Strings& hook, const Json& payload, const std::string& words) const {
		const Json answer = answerTo(hook, payload);
		test.check(label, answer["decision"] == "block" && text::contains(answer["reason"].text(), words), answer.plain());
	}

	void isQuiet(const std::string& label, const Strings& hook, const Json& payload, const variables& changes = {}) const {
		const Json answer = answerTo(hook, payload, changes);
		test.check(label, answer.isNull(), answer.plain());
	}

	// What it answers, checked to come long before a hook would whose time grows with the square of its input.
	Json soonAnswerTo(const std::string& label, const Strings& hook, const Json& payload) const {
		const double begun = wallClock::preciseNow();
		const Json answer = answerTo(hook, payload);
		const double taken = wallClock::preciseNow() - begun;
		test.check(label + ", in good time", taken < 20, text::format("%.1f seconds", taken));
		return answer;
	}

	// What the reviewer answers from here on, '' for a run that fails; what it was asked before is forgotten.
	void reviewerSays(const std::string& output) const {
		test.write("reviewer/argv", "");
		test.write("reviewer/prompt", "");
		testEnvironment::set("FAKE_OUTPUT", output);
	}

	static std::string verdict(const std::string& word, const Json& findings = Json::list(),
		const Json& warnings = Json::list()) {
		return Json::object({{"verdict", word}, {"findings", findings}, {"warnings", warnings},
			{"checked", Json::list()}}).plain();
	}

	// '' when the reviewer has not been asked.
	std::string prompt() const { return test.read("reviewer/prompt"); }

	// The content of each file the reviewer was shown, by the name it had.
	orderedMap<std::string, std::string> reviewed() const {
		orderedMap<std::string, std::string> contents;
		const std::string asked = prompt();
		const std::size_t start = asked.find("\n{");
		if(start == std::string::npos) return contents;
		const Json changeset = Json::parse(asked.substr(start + 1)).value;
		for(const Json& file : changeset["files"].items()) contents[file["file"].text()] = file["content"].text();
		return contents;
	}

	// The value the reviewer was given for an option.
	std::string reviewerOption(const std::string& name) const {
		const Strings given = text::split("\n", test.read("reviewer/argv"));
		const auto found = std::find(given.begin(), given.end(), name);
		if(found == given.end() || found + 1 == given.end()) return "";
		return *(found + 1);
	}

	static Json bash(const std::string& command) {
		return Json::object({{"tool_name", "Bash"}, {"tool_input", Json::object({{"command", command}})}});
	}

	// A call of an ft tool, with its answer when one is given.
	static Json ftCall(const std::string& tool, const Json& input, const std::string& session,
		const std::optional<std::string>& answer = std::nullopt, const std::string& folder = "/") {
		Json payload = Json::object({{"session_id", session}, {"cwd", folder}, {"tool_name", "mcp__ftmcp__" + tool},
			{"tool_input", input}});
		if(answer) payload["tool_response"] = Json::list({Json::object({{"type", "text"}, {"text", *answer}})});
		return payload;
	}

	// An edit made in the project's folder, by files and their ops. The default answer names a file of no such map.
	Json projectEdit(const Json& input, const std::string& session,
		const std::string& answer = wrote("/p/refused.php")) const {
		return ftCall("ft_batch", input, session, answer, project);
	}

	// The end of a turn in the project's folder.
	Json turnEnd(const std::string& session) const {
		return Json::object({{"session_id", session}, {"cwd", project}});
	}

	// What the linter keeps of a session, null for nothing.
	Json lintState(const std::string& session) const {
		return Json::parse(test.read("home/.claude/clean-code-state/" + session + ".json")).value;
	}

	static Json replacing(const std::string& anchor, const std::string& with) {
		return Json::list({Json::object({{"op", "replace"}, {"anchor", anchor}, {"with", with}})});
	}

	// What ft_batch answers when it wrote a file.
	static std::string wrote(const std::string& path) {
		return Json::object({{"status", "success"}, {"written", Json::list({Json::object({{"file", path}, {"edits", 1}})})},
			{"failed", Json::list()}}).plain();
	}

private:
	static constexpr const char* REVIEWER = R"SH(#!/bin/sh
printf '%s\n' "$@" > "$FAKE_LOG/argv"
cat > "$FAKE_LOG/prompt"
if [ -z "$FAKE_OUTPUT" ]; then
	echo '{"type":"result","is_error":true}'
	exit 0
fi
printf '{"type":"result","is_error":false,"structured_output":%s}\n' "$FAKE_OUTPUT"
)SH";

	testCase& test;
	Strings command;
	std::string home;
	std::string project;

	static std::string textOf(const Json& payload) {
		return payload.encoded({}).value_or("");
	}

	programAnswer run(const Strings& hook, const std::string& input, const variables& changes) const {
		Strings words = command;
		words.insert(words.end(), hook.begin(), hook.end());
		return programAnswer::of(words, {.input = input, .folder = project, .environment = testEnvironment::with(changes)});
	}
};
