// How codeloop starts claude, and the calls it refuses before a model has cost anything.
#include "loopHome.h"
#include "programVersion.h"

#include <sys/stat.h>

namespace {
	bool hasAll(const std::string& words, const Strings& parts) {
		return std::ranges::all_of(parts, [&](const std::string& part) { return text::contains(words, part); });
	}

	void whatClaudeIsStartedWith(testCase& test) {
		const loopHome home(test);
		for(const char* name : {"CLAUDECODE", "CLAUDE_CODE_CHILD_SESSION"}) testEnvironment::set(name, "1");
		testEnvironment::set("ANTHROPIC_API_KEY", "secret");
		home.plays({Json::object({{"calls", Json::list({Json::list({"ft_env", Json::object()})})}})});
		const programAnswer run = home.run({"--no-sandbox", "--model", "opus", "--effort=high", "--check", "true"});
		test.same("it runs", run.exit, 0);
		const Strings given = home.argumentsGiven().texts();
		test.same("without a window, in lines of JSON both ways", Strings(given.begin(), given.begin() + 6),
			Strings{"-p", "--input-format", "stream-json", "--output-format", "stream-json", "--verbose"});
		test.check("the results of the check are among them", text::isOneOf("--include-hook-events", given));
		test.same("with no built-in tool but the one that loads the ft tools", home.optionGiven("--tools"), "ToolSearch");
		test.same("no settings of the user or the project", home.optionGiven("--setting-sources"), "");
		test.check("no other MCP server", text::isOneOf("--strict-mcp-config", given));
		test.same("the ft tools are allowed", home.optionGiven("--allowedTools"), "mcp__ftmcp,ToolSearch");
		test.same("and nobody is asked for others", home.optionGiven("--permission-mode"), "dontAsk");
		test.same("the model", home.optionGiven("--model"), "opus");
		test.same("the effort", home.optionGiven("--effort"), "high");
		test.same("it does not take itself for a part of another session", home.environmentGiven("CLAUDECODE"), "");
		test.same("nor for the child of one", home.environmentGiven("CLAUDE_CODE_CHILD_SESSION"), "");
		test.same("nor read a CLAUDE.md of the user", home.environmentGiven("CLAUDE_CODE_DISABLE_CLAUDE_MDS"), "1");
		test.same("claude has the user's key", home.environmentGiven("ANTHROPIC_API_KEY"), "secret");
		const Json servers = Json::parse(home.optionGiven("--mcp-config")).value;
		test.same("the tools do not", servers["mcpServers"]["ftmcp"]["env"], Json::object({{"ANTHROPIC_API_KEY", ""}}));

		const std::string line = loopHome::lastLine(run);
		const std::optional<struct stat> transcript = files::status(line.substr(line.rfind(' ') + 1));
		test.check("only the user can read the transcript", transcript && (transcript->st_mode & 0777) == 0600, line);
	}

	void theVersion(testCase& test) {
		const loopHome home(test);
		const programAnswer version = home.run({}, "--version");
		test.check("--version is the version of ft", version.exit == 0
			&& version.output == "codeloop " + programVersion::text() + "\n", version.all());
	}

	void theSystemPrompt(testCase& test) {
		const loopHome home(test);
		const auto promptWith = [&](const Strings& options) {
			home.plays({Json::object()});
			const programAnswer run = home.run(options);
			if(run.exit != 0) test.stop("the run failed: " + run.all());
			return home.optionGiven("--system-prompt");
		};
		std::string prompt = promptWith({"--no-sandbox", "--check", "true"});
		test.check("it names the folder and the tests", hasAll(prompt, {"in the folder " + home.projectFolder() + ",",
			"The tests of the project are \"true\". They run by themselves after each edit"}), prompt);
		test.check("and no file that is not there", !text::contains(prompt, "CLAUDE.md"), prompt);
		test.check("nor a sandbox", !text::contains(prompt, "TMPDIR"), prompt);
		test.write("project/AGENTS.md", "Use tabs.\n");
		prompt = promptWith({"--no-sandbox"});
		test.check("the project's own rules are to be read", text::contains(prompt, "Begin with reading AGENTS.md"),
			prompt);
		test.check("tests.php may come later", text::contains(prompt, "are \"tests.php\", if it has that file."),
			prompt);
	}

	void aDryRun(testCase& test) {
		const loopHome home(test);
		const programAnswer run = home.run({"--dry-run", "--check", "make check", "--read", test.pathOf("home"),
			"--network"}, "it's a task");
		test.same("it ends well", run.exit, 0);
		test.check("it shows the command, the settings, the server, the prompt and the task", hasAll(run.output,
			{test.pathOf("programs/claude"), "--input-format", "PostToolUse",
				"mcp__ftmcp__ft_batch|mcp__ftmcp__ft_write|mcp__ftmcp__ft_replace", "mcpServers", "You are a coding agent",
				"it's a task"}), run.output);
		const std::string afterCommand = text::split("Its settings:\n", run.output).back();
		const Json settings = Json::parse(text::split("\n\nIts MCP servers:", afterCommand)[0]).value;
		const std::string hook = settings["hooks"]["PostToolUse"].at(0)["hooks"].at(0)["command"].text();
		test.check("the hook is codeloop itself, with the tests and the sandbox of the run", hasAll(hook,
			{"/codeloop'", "hook", "make check", "--read", test.pathOf("home"), "--network"}), hook);
		test.same("nothing was started", test.read("log/arguments"), "");
		test.check("and nothing written", !files::exists(test.pathOf("home/.local")));
	}

	void callsItRefuses(testCase& test) {
		const loopHome home(test);
		home.plays({Json::object()});
		test.makeFolder("caf\xE9");
		const std::vector<std::pair<Strings, std::string>> wrong = {
			{{"--colour", "red"}, "there is no option --colour"},
			{{"two"}, "the task is one argument, so put it in quotes"},
			{{"--budget", "much"}, "--budget takes dollars"},
			{{"--budget", "0"}, "--budget takes dollars"},
			{{"--turns", "0"}, "--turns takes a number from 1 up"},
			{{"--effort", "some"}, "--effort is one of low, medium"},
			{{"--folder", "nowhere"}, "--folder nowhere: No such file or directory"},
			{{"--read="}, "--read needs a value"},
			{{"--model="}, "--model needs a value"},
			{{"--no-sandbox", "--network"}, "--no-sandbox leaves it out"},
			{{"--budget", "1e999"}, "--budget takes dollars"},
			{{"--check", "  "}, "--check needs a value"},
			{{"--network=yes"}, "--network takes no value"},
			{{"--model", "--effort", "high"}, "--model needs a value"},
			{{"--folder", test.pathOf("caf\xE9")}, "is not UTF-8"},
		};
		for(const auto& [options, words] : wrong) test.answers(text::join(" ", options), home.run(options), 2, words);
		test.answers("no task", programAnswer::of({builtPrograms::path("codeloop")}), 2, "there is no task");
		test.answers("an empty one", home.run({}, " "), 2, "the task is empty");
		test.answers("tests that are not there", home.run({"--no-sandbox", "--check", "tests.sh"}), 1,
			"--check tests.sh is no file in " + home.projectFolder() + " and no program on PATH");
		test.write("project/tests.sh", "exit 0\n");
		test.answers("tests that cannot be run", home.run({"--no-sandbox", "--check", "tests.sh"}), 1,
			"tests.sh is not executable");
		test.check("none of them leaves a transcript", !files::exists(test.pathOf("home/.local")));
		testEnvironment::set("PATH", "/usr/bin:/bin");
		test.answers("no claude", home.run({}), 1, "there is no program claude on PATH");
		test.same("claude was never started", test.read("log/arguments"), "");
	}

	void helpAskedFor(testCase& test) {
		const loopHome home(test);
		home.plays({Json::object()});
		test.answers("--help is no error", home.run({}, "--help"), 0, "codeloop [options] \"<task>\"");
		test.answers("nor after a task", home.run({"--no-sandbox", "task"}, "--help"), 0,
			"codeloop [options] \"<task>\"");
		test.same("which is not begun", home.messages().size(), 0);
		home.run({"--no-sandbox", "--"}, "--help");
		test.same("after a -- it is the task", home.messages(), Strings{"--help"});
	}

	// The project is the current folder of claude, and not the one the PATH is read from.
	void aPathFromHere(testCase& test) {
		const loopHome home(test);
		home.plays({Json::object()});
		testEnvironment::set("PATH", "../programs:/usr/bin:/bin");
		test.same("claude is found by a relative entry of PATH", home.run({"--no-sandbox", "--folder", "/"}).exit, 0);
	}

	const testGroup GROUP("codeloop", {{"what claude is started with", whatClaudeIsStartedWith},
		{"the version", theVersion}, {"the system prompt", theSystemPrompt}, {"a dry run", aDryRun},
		{"calls it refuses", callsItRefuses}, {"help asked for", helpAskedFor}, {"a path from here", aPathFromHere}});
}
