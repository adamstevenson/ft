#include "claudeCommand.h"

#include "checkHooks.h"
#include "claudeKeys.h"
#include "claudeSettings.h"
#include "fail.h"
#include "files.h"
#include "hookProgram.h"
#include "numbers.h"
#include "process.h"
#include "projectCheck.h"

#include <cstdlib>
#include <unistd.h>

namespace {
	constexpr int NOT_STARTED = 127;
	const std::string SERVER = "mcp__ftmcp";
	const Strings INSTRUCTION_FILES = {"CLAUDE.md", "AGENTS.md"};

	// What a session of Claude Code that calls codeloop has set for itself.
	const Strings OF_ANOTHER_SESSION = {"CLAUDECODE", "CLAUDE_CODE_AGENT", "CLAUDE_CODE_BRIDGE_SESSION_ID",
		"CLAUDE_CODE_CHILD_NOTES_DIR", "CLAUDE_CODE_CHILD_SESSION", "CLAUDE_CODE_ENTRYPOINT",
		"CLAUDE_CODE_MESSAGING_SOCKET", "CLAUDE_CODE_MESSAGING_TOKEN", "CLAUDE_CODE_SESSION_ATTENDED",
		"CLAUDE_CODE_SESSION_ID", "CLAUDE_EFFORT", "CLAUDE_JOB_DIR", "CLAUDE_PID", "CLAUDE_PROJECT_DIR"};

	// The project's CLAUDE.md is named in the prompt; the user's own is written for sessions with other tools.
	const Strings SWITCHED_ON = {"CLAUDE_CODE_DISABLE_CLAUDE_MDS", "CLAUDE_CODE_DISABLE_AUTO_MEMORY",
		"DISABLE_AUTOUPDATER"};

	// An entry of PATH may be relative to the current folder, and the program is started in another.
	std::string foundOnPath(const std::string& name) {
		const std::string found = process::find(name);
		if(found.empty() || text::startsWith(found, "/")) return found;
		return files::currentFolder() + "/" + found;
	}

	std::string foundProgram(const std::string& name) {
		const std::string beside = process::find(files::folderOf(process::ownPath()) + "/" + name);
		if(!beside.empty()) return beside;
		return foundOnPath(name);
	}

	std::string foundServer() {
		const std::string server = foundProgram("ft-mcp");
		if(server.empty()) fail("codeloop: ft-mcp, which has the tools, is neither beside codeloop nor on PATH");
		return server;
	}

	std::string foundClaude() {
		const std::string claude = foundOnPath("claude");
		if(!claude.empty()) return claude;
		fail("codeloop: there is no program claude on PATH; codeloop runs Claude Code, so install that first");
	}

	Strings serverWordsOf(const loopCall& call) {
		Strings words = {foundServer()};
		if(!call.isSandboxed) return words;
		words.insert(words.end(), {"--sandbox", call.folder});
		const Strings openings = call.openings();
		words.insert(words.end(), openings.begin(), openings.end());
		return words;
	}

	Json serversOf(const Strings& words) {
		Json server = Json::object({{"type", "stdio"}, {"command", words[0]},
			{"args", Strings(words.begin() + 1, words.end())}});
		const Json emptied = claudeKeys::emptied();
		if(emptied.size() > 0) server["env"] = emptied;
		return Json::object({{"mcpServers", Json::object({{"ftmcp", server}})}});
	}

	std::string hookWordsOf(const loopCall& call) {
		Strings words = {"hook", "--folder", call.folder, "--check", call.check};
		const Strings openings = call.openings();
		words.insert(words.end(), openings.begin(), openings.end());
		if(!call.isSandboxed) words.push_back("--no-sandbox");
		return text::shellLine(words);
	}

	Json hooksOf(const loopCall& call) {
		claudeSettings settings("", "codeloop");
		settings.putHook(checkHooks::autoCheck(call.check)->place(), hookProgram::command(hookWordsOf(call)), {});
		return Json::parse(settings.text()).value;
	}

	// '' for a project that has none.
	std::string aboutInstructions(const std::string& folder) {
		Strings found;
		for(const std::string& name : INSTRUCTION_FILES) {
			if(files::isFile(folder + "/" + name)) found.push_back(name);
		}
		if(found.empty()) return "";
		return " Begin with reading " + text::join(" and ", found) + " there: it holds the rules of the project.";
	}

	std::string aboutTests(const loopCall& call) {
		std::string tests = "The tests of the project are \"" + call.check + "\"";
		if(!call.isCheckGiven) tests += ", if it has that file";
		return tests + ". They run by themselves after each edit by ft_batch, ft_write or ft_replace, and what they "
			"say follows the answer to the edit, in a line that begins with \"check:\". Read it before you decide on "
			"the next step, and do not run them yourself unless you changed nothing. Never say that the task is "
			"complete while they fail.";
	}

	std::string aboutLimits(const loopCall& call) {
		if(!call.isSandboxed) return "";
		std::string limits = "The tools and the programs they start can write only in this folder";
		if(!call.writable.empty()) limits += ", in " + text::join(", ", call.writable);
		limits += " and in the temporary folder that TMPDIR names";
		if(!call.hasNetwork) limits += ", and have no network";
		return "\n\n" + limits + ". When the task needs more than that, say so and do what can be done without it.";
	}

	std::string promptOf(const loopCall& call) {
		return "You are a coding agent. You work in the folder " + call.folder + ", and a relative path starts there."
			+ aboutInstructions(call.folder) + " Do everything with the tools whose names begin with mcp__ftmcp__: "
			"read and search, edit and create, and run programs. Load a tool that is not loaded yet with "
			"ToolSearch.\n\n" + aboutTests(call) + aboutLimits(call) + "\n\nNobody can answer a question while you "
			"work. Decide yourself, and say at the end what you assumed. When the task is complete, reply in plain "
			"text with a short account of what you changed.";
	}

	// Without ToolSearch every request to the model would carry the descriptions of all the ft tools.
	Strings lineOf(const loopCall& call, const Json& servers, const Json& settings, const std::string& prompt) {
		Strings line = {foundClaude(), "-p", "--input-format", "stream-json", "--output-format", "stream-json",
			"--verbose", "--include-hook-events"};
		if(!call.model.empty()) line.insert(line.end(), {"--model", call.model});
		line.insert(line.end(), {"--effort", call.effort, "--max-budget-usd", numbers::exact(call.budget),
			"--no-session-persistence", "--setting-sources", "", "--settings", settings.plain(),
			"--strict-mcp-config", "--mcp-config", servers.plain(), "--tools", "ToolSearch",
			"--allowedTools", SERVER + ",ToolSearch", "--permission-mode", "dontAsk", "--system-prompt", prompt});
		return line;
	}
}

claudeCommand::claudeCommand(const loopCall& call)
	: folder(call.folder), serverLine(serverWordsOf(call)), prompt(promptOf(call)), hooks(hooksOf(call)),
		configuration(serversOf(serverLine)) {
	line = lineOf(call, configuration, hooks, prompt);
}

int claudeCommand::become(const Strings& command, const std::string& temporary) const {
	if(::chdir(folder.c_str()) != 0) {
		files::setSystemProblem();
		console::err("codeloop: cannot enter " + folder + ": " + files::lastProblem() + "\n");
		return NOT_STARTED;
	}
	for(const std::string& name : OF_ANOTHER_SESSION) ::unsetenv(name.c_str());
	for(const std::string& name : SWITCHED_ON) ::setenv(name.c_str(), "1", 1);
	for(const char* name : {"TMPDIR", "CLAUDE_CODE_TMPDIR"}) ::setenv(name, temporary.c_str(), 1);
	process::become(command[0], Strings(command.begin() + 1, command.end()));
	console::err("codeloop: cannot start " + command[0] + ": " + files::lastProblem() + "\n");
	return NOT_STARTED;
}
