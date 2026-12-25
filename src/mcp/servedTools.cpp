#include "servedTools.h"

#include "batchTool.h"
#include "ftCall.h"
#include "ftProgram.h"
#include "ftSchema.h"
#include "gitRun.h"
#include "jobTool.h"
#include "pipeTool.h"
#include "programTools.h"
#include "servedInstructions.h"
#include "showTool.h"
#include "stepTools.h"
#include "toolGroups.h"
#include "toolMentions.h"
#include "toolStep.h"

namespace {
	Json parameter(const std::string& type, const std::string& description = "") {
		Json schema = Json::object({{"type", type}});
		if(!description.empty()) schema["description"] = description;
		return schema;
	}

	Json choice(const Strings& values) {
		return Json::object({{"type", "string"}, {"enum", values}});
	}

	Json textList(const std::string& description = "") {
		Json schema = Json::object({{"type", "array"}, {"items", parameter("string")}});
		if(!description.empty()) schema["description"] = description;
		return schema;
	}

	Json schemaOf(const Json& properties, const Strings& required = {}) {
		Json schema = Json::object({{"type", "object"}, {"properties", properties}});
		if(!required.empty()) schema["required"] = required;
		return schema;
	}

	// {tool, ...any arguments of its own}
	Json stepSchema() {
		return Json::object({{"type", "object"},
			{"description", "{tool, ...its arguments}" + toolMentions::advice(", as in ft_pipe")},
			{"properties", Json::object({{"tool", parameter("string")}})}, {"required", Strings{"tool"}},
			{"additionalProperties", true}});
	}

	Json shared(const std::string& name) {
		return sharedParams::property(name);
	}

	void setCalls(mcpTool& tool, const Json& definition) {
		if(tool.name == "ft_batch") {
			tool.answer = batchTool::run;
		} else if(tool.name == "ft_show") {
			const std::shared_ptr<showTool> show = std::make_shared<showTool>(definition["params"]);
			tool.answer = [show](const Json& arguments) { return show->run(arguments); };
		} else {
			tool.answer = [definition](const Json& arguments) { return ftCall::answer(definition, arguments); };
			tool.outcome = [definition](const Json& arguments) { return ftCall::outcome(definition, arguments); };
		}
	}

	mcpTool ftTool(const Json& definition) {
		mcpTool tool{definition["name"].text(), definition["description"].text(), definition["inputSchema"], nullptr};
		setCalls(tool, definition);
		tool.synonyms = definition["synonyms"];
		tool.valueFlags = definition["valueFlags"];
		tool.fileFlags = definition["fileFlags"];
		tool.coveredParams = definition["coveredParams"];
		tool.primaryList = definition["primaryList"].text();
		for(const auto& [name, param] : definition["params"].fields()) {
			if(param.has("whenTrue")) tool.whenTrue[name] = param["whenTrue"];
		}
		return tool;
	}

	mcpTool gitTool() {
		return {"ft_git",
			"Run ONE git command, no shell: add, restore, commit, and read-only ones (status, diff, log, show, blame, "
			"grep, shortlog, rev-parse, ls-files...; tag and branch to list). args is git's argv, one token per "
			"element (a multi-line -m message is one). push, pull, fetch, reset, checkout, rebase and merge are for "
			"the owner."
			+ toolMentions::advice(" To count (git log --format=%an | sort | uniq -c), pipe a git step into ft_tally with "
				"ft_pipe."),
			schemaOf(Json::object({
				{"dir", parameter("string", "A path in the repository (git -C; default: base)")},
				{"args", textList("git argv without \"git\", e.g. [\"status\", \"--short\"]")},
			}), {"args"}),
			gitRun::run};
	}

	mcpTool runTool() {
		return {"ft_run",
			"Run a PHP file, or inline PHP as code (php -r), in base; returns the exit code and capped output. args "
			"and stdin go to the script; hardened=true sandboxes code you do not trust."
			+ toolMentions::advice(" To filter its output: ft_pipe.") + toolMentions::advice(" Numbers in it: ft_stats.")
			+ toolMentions::advice(" Many files: ft_each."),
			schemaOf(Json::object({
				{"file", parameter("string",
					"The .php file, or give code" + toolMentions::advice(" (other languages: ft_exec)"))},
				{"base", shared("base")},
				{"args", textList()},
				{"stdin", parameter("string")},
				{"code", parameter("string", "Inline PHP; <?php is optional")},
				{"timeout", parameter("integer", "Seconds (default 300)")},
				{"hardened", parameter("boolean", "Sandbox the run to base")},
			})),
			phpRun::run};
	}

	std::string programsWords() {
		return text::replace("curl,", "curl (reading only),", text::join(", ", programExec::programs()));
	}

	mcpTool execTool() {
		std::string refusals;
		if(programExec::sendsToOtherTools()) refusals = " A program with its own ft tool is refused naming that tool.";
		mcpTool tool = {"ft_exec",
			"Run one allow-listed program with no shell; returns the exit code and capped output: " + programsWords()
			+ "." + refusals
			+ toolMentions::advice(" As an ft_pipe step it reads piped text: [{tool:\"run\", file:\"x.php\"}, {tool:\"exec\", "
				"pipe:\"text\", command:\"jq\", args:[\".\"]}].")
			+ toolMentions::advice(" The same command over many files or items: ft_each."),
			schemaOf(Json::object({
				{"command", parameter("string")},
				{"args", textList("Its arguments, unquoted")},
				{"base", shared("base")},
				{"stdin", parameter("string")},
				{"timeout", parameter("integer", "Seconds (default 300)")},
			}), {"command", "base"}),
			programExec::run};
		tool.refusal = programExec::refusal;
		return tool;
	}

	mcpTool eachStepTool(const toolStep& step) {
		return {"ft_each",
			"Run one step per item (for loops, xargs): {item} in its arguments takes each item; {basename}, {stem}, "
			"{ext}, {dir} read it as a path. Items come from items, files (paths or globs) or stdin lines. Answers "
			"with a row per item and each failure's output."
			+ toolMentions::advice(" E.g. step={tool:\"run\", file:\"{item}\"}, files=[\"tests/*.php\"]."),
			schemaOf(Json::object({
				{"step", stepSchema()},
				{"items", textList()},
				{"files", shared("files")},
				{"stdin", parameter("string", "One item per line")},
				{"base", shared("base")},
				{"stop_on_failure", parameter("boolean", "Stop at the first failed item")},
				{"max_items", parameter("integer", "Most items run (default 100)")},
			}), {"step"}),
			[tool = eachTool(step)](const Json& arguments) { return tool.run(arguments); }};
	}

	mcpTool retryStepTool(const toolStep& step) {
		return {"ft_retry",
			"Re-run one step until it works (exit 0, or until_pattern matches), in place of until-sleep loops: waits "
			"interval (default 2s), doubling to 10s, and gives up after timeout (default 60s) or attempts."
			+ toolMentions::advice(" E.g. step={tool:\"exec\", command:\"curl\", args:[\"-sf\", "
				"\"http://127.0.0.1:8000/\"]}."),
			schemaOf(Json::object({
				{"step", stepSchema()},
				{"until_pattern", parameter("string", "PCRE the output must match, in place of exit 0")},
				{"timeout", parameter("number", "Seconds before giving up (default 60)")},
				{"attempts", parameter("integer", "Most attempts")},
				{"interval", parameter("number", "First wait in seconds (default 2)")},
				{"base", shared("base")},
			}), {"step"}),
			[tool = retryTool(step)](const Json& arguments) { return tool.run(arguments); }};
	}

	mcpTool backgroundTool(const mcpTool::Handler& kill) {
		std::string programs = toolMentions::advice("ft_exec's list and php");
		if(programs.empty()) programs = "php, " + programsWords();
		return {"ft_job",
			"Background programs (cmd &, nohup, tail -f, kill). start runs command with args in base, detached with a "
			"log, and answers id, pid and early output; status; log shows lines since the last log; stop sends TERM, "
			"then KILL after grace, to the job and its children; clean forgets ended jobs. Jobs belong to base and "
			"outlive the server. Programs: "
			+ programs + ".",
			schemaOf(Json::object({
				{"action", choice({"start", "status", "log", "stop", "clean"})},
				{"command", parameter("string", "start: the program")},
				{"args", textList("start: its arguments")},
				{"base", parameter("string", "Dir the job runs in and belongs to")},
				{"id", parameter("string", "The job; on start, an optional name for it")},
				{"lines", parameter("integer", "log: most lines shown (default 100)")},
				{"grace", parameter("number", "stop: seconds before KILL (default 3)")},
			}), {"action"}),
			[tool = jobTool(kill)](const Json& arguments) { return tool.run(arguments); }};
	}

	// What a step with pipe:"text" does with the output before it, by the tools that take it.
	std::string pipedTextWords() {
		Strings uses;
		const Strings readers = toolMentions::shown({"grep", "tally", "stats", "show"});
		if(!readers.empty()) uses.push_back("as content to " + text::join(", ", readers));
		Strings lists;
		for(const auto& [tool, list] : orderedMap<std::string, std::string>{
				{"http", "urls"}, {"reach", "targets"}, {"port", "ports"}, {"kill", "pids"}}) {
			if(!toolMentions::isHidden(tool)) lists.push_back(tool + " " + list);
		}
		if(!lists.empty()) uses.push_back("one item per line to " + text::join(", ", lists));
		if(uses.empty()) return "";
		return ": " + text::join("; ", uses);
	}

	std::string refusedStepsWords() {
		const Strings refused = pipeTool::refusedNames();
		if(refused.empty()) return "";
		return " Not steps: " + text::join(", ", refused) + ".";
	}

	mcpTool chainTool(const toolTable& tools) {
		const Strings examples = toolMentions::shown({"show", "grep", "run", "stats"});
		std::string naming = "Without ft_";
		if(!examples.empty()) naming += ": " + text::join(", ", examples) + "...";
		const Json step = Json::object({{"type", "object"}, {"properties", Json::object({
				{"tool", parameter("string", naming)},
				{"pipe", choice({"text", "files"})},
				{"as", parameter("string")},
				{"from", parameter("string")},
			})}, {"required", Strings{"tool"}}, {"additionalProperties", true}});
		return {"ft_pipe",
			"Several ft calls in ONE call: independent ones, or a shell pipeline. A step is {tool, pipe?, as?, from?, ...its own"
			" arguments}; tool is any ft tool, loaded or not. A step without pipe runs alone and shows its output. "
			"pipe:\"text\" feeds the previous output" + pipedTextWords()
			+ ". pipe:\"files\" feeds the files it names. as:\"n\" saves an output; from:\"n\" reads it later."
			+ toolMentions::advice(" php t.php | grep FAIL = [{tool:\"run\", file:\"t.php\"}, {tool:\"grep\", pipe:\"text\", "
				"pattern:\"FAIL\"}].")
			+ refusedStepsWords() + " " + pipeTool::signaturesOf(tools),
			schemaOf(Json::object({{"steps", Json::object({{"type", "array"}, {"items", step}})},
				{"base", shared("base")}}), {"steps"}),
			[tool = pipeTool(tools)](const Json& arguments) { return tool.run(arguments); }};
	}

	mcpTool relayTool() {
		return {"ft_rs",
			"Run ONE single-line shell command on a remote host, through the relay program the user set up; returns its output "
			"and exit code. The relay takes the command as its one argument and runs in dir. Set timeout to cover the command.",
			schemaOf(Json::object({
				{"command", parameter("string", "One line of shell")},
				{"dir", parameter("string", "The local folder the relay runs in (default: home)")},
				{"timeout", parameter("integer", "Seconds (default 300)")},
			}), {"command"}),
			remoteShell::run};
	}
}

Strings servedTools::leftOutBy(const ftSettings& settings) {
	Strings leftOut = toolGroups::toolNames();
	std::erase_if(leftOut, [&](const std::string& tool) { return settings.serves(tool); });
	return leftOut;
}

toolTable servedTools::table() {
	toolTable tools;
	const auto add = [&](mcpTool tool) {
		const std::string name = mcpTool::stepName(tool.name);
		if(toolMentions::isHidden(name)) return;
		tool.isAlwaysLoaded = text::isOneOf(name, servedInstructions::ALWAYS_LOADED);
		tools.push_back(std::make_shared<const mcpTool>(std::move(tool)));
	};
	// ft_job stops what it started with it, also when ft_kill is not served.
	mcpTool::Handler kill;
	const Json definitions = ftProgram::tools();
	for(const Json& definition : definitions.items()) {
		const mcpTool tool = ftTool(definition);
		if(tool.name == "ft_kill") kill = tool.answer;
		add(tool);
	}
	add(gitTool());
	add(runTool());
	add(execTool());
	// These make one call of the tools above again and again, and answer as those do, so they are pipe steps too.
	const toolStep step(tools);
	add(eachStepTool(step));
	add(retryStepTool(step));
	add(backgroundTool(kill));
	add(chainTool(tools));
	add(relayTool());
	return tools;
}
