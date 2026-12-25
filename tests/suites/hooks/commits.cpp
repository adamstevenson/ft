// ft-hook's reviewGate: what of a commit the reviewer is shown, what it is asked, and what its verdict does.
#include "commitChecks.h"
#include "reviewPass.h"

namespace {
	const Strings GATE = {"reviewGate"};
	const std::string LIBRARY = "<?php\nfunction alpha() { return 1; }\nfunction beta() { return alpha(); }\n";

	std::string numberedLines(int count) {
		std::string lines;
		for(int number = 0; number < count; number++) {
			lines += "$v" + std::to_string(number) + " = " + std::to_string(number) + ";\n";
		}
		return lines;
	}

	// Forty functions that no change touches, too long together for the file to be shown whole.
	std::string fillerFunctions(const std::string& indent, const std::string& declaration) {
		const std::string words = text::repeat("filler padding ", 20);
		std::string functions;
		for(int number = 0; number < 40; number++) {
			const std::string name = std::to_string(number);
			functions += "\n" + indent + "// " + words + "\n" + indent + declaration + " filler" + name + "() {\n" + indent
				+ "\treturn " + name + ";\n" + indent + "}\n";
		}
		return functions;
	}

	// A repository with a change of every kind in it, none of them staged.
	commitChecks changedRepository(testCase& test) {
		commitChecks commits(test, "repository");
		const std::string bigPhp = "<?php\nclass Big {\n\tpublic function target() {\n\t\t$first = 1;\n"
			+ text::repeat("\t\t$more = 1;\n", 18) + "\t\treturn $last;\n\t}\n"
			+ fillerFunctions("\t", "public function") + "}\n";
		const std::string bigCpp = "int target() {\n\tint first = 1;\n" + text::repeat("\tfirst += 1;\n", 18)
			+ "\treturn first;\n}\n" + fillerFunctions("", "int");
		const std::string medium = "<?php\nfunction changed() {\n\treturn 1;\n}\n" + text::repeat("// spacer\n", 10)
			+ "function untouched() {\n\treturn 2;\n}\n";
		const std::string script = "<?php\n" + numberedLines(1500);
		const std::string tool = "#!/usr/bin/env php\n<?php\necho 1;\n";
		const std::string deep = "<?php\nfunction deep() { return 1; }\n";
		struct change {
			std::string name;
			std::string before;
			std::string after;
		};
		const std::vector<change> changes = {
			{"tool", tool, tool + "echo 2;\n"},
			{"notes", "plain notes\n", "more notes\n"},
			{"lib.php", "<?php\nfunction alpha() { return 1; }\n", LIBRARY},
			{"big.php", bigPhp, text::replace("$first = 1;", "$first = 2;", bigPhp)},
			{"big.cpp", bigCpp, text::replace("int first = 1;", "int first = 2;", bigCpp)},
			{"medium.php", medium, text::replace("\treturn 1;", "\treturn 3;", medium)},
			{"sub/deep.php", deep, deep + "function deeper() { return deep(); }\n"},
			{"app.js", "let a=" + text::repeat("a", 3000) + ";\n", "let a=" + text::repeat("b", 3000) + ";\n"},
			{"script.php", script, text::replace("$v700 = 700;", "$v700 = -700;", script)},
		};
		for(const change& changed : changes) commits.write(changed.name, changed.before);
		commits.git("git add -A && git commit -q -m base");
		for(const change& changed : changes) commits.write(changed.name, changed.after);
		return commits;
	}

	// A repository whose library alone has a change.
	commitChecks changedLibrary(testCase& test) {
		commitChecks commits(test, "repository");
		commits.write("lib.php", "<?php\nfunction alpha() { return 1; }\n");
		commits.git("git add -A && git commit -q -m base");
		commits.write("lib.php", LIBRARY);
		return commits;
	}

	void commandsLetThrough(testCase& test) {
		commitChecks commits = changedRepository(test);
		for(const Strings& arguments : std::vector<Strings>{{"status", "--short"}, {"log", "-3"}, {"diff"}, {}}) {
			test.same("not gated: git " + text::join(" ", arguments),
				commits.shownOf(commits.inRepository(arguments)).keys(), Json::list());
		}
		test.same("a commit of notes has no code",
			commits.shownOf(commits.inRepository({"commit", "-m", "x", "--", "notes", "docs/plan.md"})).keys(), Json::list());
		test.same("a plain commit with nothing staged has nothing to review",
			commits.shownOf(commits.inRepository({"commit", "-m", "x"})).keys(), Json::list());
	}

	void whatIsShownOfAFile(testCase& test) {
		commitChecks commits = changedRepository(test);
		const auto shown = [&](const std::string& name) {
			return commits.shownOf(commits.commitOf(name)).get(commits.pathOf(name));
		};
		const std::string tool = shown("tool");
		test.check("a script known by its #! line is code", text::contains(tool, "echo 2;"), tool);
		test.same("a folder stands for the code in it", commits.shownOf(commits.commitOf("sub")).keys(),
			Json::list({commits.pathOf("sub/deep.php")}));
		const std::string medium = shown("medium.php");
		test.check("a small file goes in whole, its changes inline", text::contains(medium, "-\treturn 1;\n+\treturn 3;")
			&& text::contains(medium, " function untouched() {"), medium);
		const std::vector<std::pair<std::string, std::string>> ends = {{"big.php", "return $last;"},
			{"big.cpp", "return first;"}};
		for(const auto& [name, end] : ends) {
			const std::string large = shown(name);
			test.check(name + " goes in as the change with its function", text::contains(large, end), large);
			test.check("and none of the other functions of " + name, !text::contains(large, "filler39"), large);
		}
		const std::string near = shown("script.php");
		test.check("a change in no function has 25 lines around it",
			text::contains(near, "$v720 = 720;") && !text::contains(near, "$v760 = 760;"), near);
		test.same("build output is not reviewed", shown("app.js"), "");
		test.check("and the skip is logged", text::contains(commits.skipLog(),
			"nothing to review  " + commits.path() + "  " + commits.pathOf("app.js")), commits.skipLog());
	}

	// The same with one file staged, which has changed once more since.
	commitChecks partlyStaged(testCase& test) {
		commitChecks commits = changedRepository(test);
		commits.git("git add lib.php");
		commits.write("lib.php", LIBRARY + "function gamma() { return 3; }\n");
		return commits;
	}

	void checkCarried(testCase& test, commitChecks& commits, const std::vector<Strings>& commands,
		const std::string& names) {
		for(const Strings& arguments : commands) {
			Strings words = arguments;
			words.insert(words.begin(), "commit");
			test.same("commit " + text::join(" ", arguments), commits.namesOf(commits.inRepository(words)), names);
		}
	}

	void commitsOfEverything(testCase& test) {
		commitChecks commits = partlyStaged(test);
		checkCarried(test, commits, {{"-a", "-m", "x"}, {"-am", "x"}, {"--all", "-m", "x"},
			{"--include", "-m", "x", "--", "medium.php"}, {"--mess", "fix"}, {"--inc", "-m", "x"},
			{"--pathspec-from-file", "list.txt", "-m", "x"}, {"-p", "-m", "x"}},
			"big.cpp, big.php, lib.php, medium.php, script.php, sub/deep.php, tool");
	}

	void commitsOfAPart(testCase& test) {
		commitChecks commits = partlyStaged(test);
		checkCarried(test, commits, {{"-m", "x"}, {"-m", "-a"}, {"-ma"}, {"-uall", "-m", "x"},
			{"--author", "A <a@a>", "-F", "msg"}, {"--message=x", "--amend"}}, "lib.php");
		checkCarried(test, commits, {{"-m", "x", "medium.php"}}, "medium.php");
		const std::string shown = commits.shownOf(commits.inRepository({"commit", "-m", "x"})).get(commits.pathOf("lib.php"));
		test.check("what is staged is reviewed, not the file on disk",
			text::contains(shown, "beta") && !text::contains(shown, "gamma"), shown);
	}

	void theQuestionAsked(testCase& test) {
		commitChecks commits = changedLibrary(test);
		commits.shownOf(commits.commitOf("lib.php"));
		test.same("the reviewer answers in JSON", commits.hooks.reviewerOption("--output-format"), "json");
		const Json schema = Json::parse(commits.hooks.reviewerOption("--json-schema")).value;
		const Json properties = schema["properties"];
		test.same("against a schema with two verdicts", properties["verdict"]["enum"], Json::list({"PASS", "BLOCK"}));
		test.same("and a path and a problem for each finding", properties["findings"]["items"]["required"],
			Json::list({"path", "problem"}));
		const std::string prompt = commits.hooks.prompt();
		test.check("it is told to look up what it is not shown", text::contains(prompt, "ft_def")
			&& text::contains(prompt, "NOT shown") && text::contains(prompt, "cannot check"), prompt);
		test.check("and given the whole Review Pass", text::contains(prompt, REVIEW_PASS), prompt);
		test.check("it blocks for a crash on an ordinary failure",
			text::contains(prompt, "an ordinary\nfailure that crashes the program"), prompt);
		test.check("but not for an exception",
			text::contains(prompt, "nor for an exception where a return code would do"), prompt);
	}

	void lookingUpWithToolsThatAreOff(testCase& test) {
		commitChecks commits = changedLibrary(test);
		test.write("home/.config/ft/config.json", R"({"tools":{"off":["def"]}})");
		commits.shownOf(commits.commitOf("lib.php"));
		const std::string left = commits.hooks.prompt();
		test.check("the reviewer is told of the tools that are on",
			text::contains(left, "ft_grep") && !text::contains(left, "ft_def"), left);
		test.write("home/.config/ft/config.json", R"({"tools":{"off":["read"]}})");
		commits.shownOf(commits.commitOf("lib.php"));
		const std::string none = commits.hooks.prompt();
		test.check("and of none when none is", text::contains(none, "NOT shown. A claim you cannot check")
			&& !text::contains(none, "ft_"), none);
	}

	// The names of the tools ft-mcp serves: "ft_show".
	Strings servedTools() {
		const std::string request = R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})" "\n";
		const Json listed = programAnswer::of({builtPrograms::path("ft-mcp")}, {.input = request}).json();
		Strings names;
		for(const Json& tool : listed["result"]["tools"].items()) names.push_back(tool["name"].text());
		return names;
	}

	void theToolsOfTheReviewer(testCase& test) {
		const Strings readOnly = {"show", "grep", "ls", "stats", "tally", "ps", "outline", "index", "def", "find", "stat",
			"du", "df", "hash", "diff", "tail", "json", "table", "decode", "secrets", "git_status", "wait", "limits",
			"env", "mem", "service", "cron", "sys", "whoami", "time", "port", "dns", "tls", "reach"};
		commitChecks commits = changedLibrary(test);
		commits.shownOf(commits.commitOf("lib.php"));
		const Strings denied = text::split(" ", commits.hooks.reviewerOption("--disallowedTools"));
		Strings allowedAndDenied;
		for(const std::string& tool : text::split(" ", commits.hooks.reviewerOption("--allowedTools"))) {
			if(text::isOneOf(tool, denied)) allowedAndDenied.push_back(tool);
		}
		test.same("it may use nothing that is denied", allowedAndDenied, Json::list());
		const Strings served = servedTools();
		Strings unjudged;
		for(const std::string& tool : served) {
			const bool isReader = text::isOneOf(text::part(tool, 3), readOnly);
			if(!isReader && !text::isOneOf("mcp__ftmcp__" + tool, denied)) unjudged.push_back(tool);
		}
		test.check("ft-mcp lists its tools", served.size() > 40, text::join(" ", served));
		test.same("every tool ft-mcp serves reads only or is denied", unjudged, Json::list());
	}

	void verdicts(testCase& test) {
		commitChecks commits = changedLibrary(test);
		const hookChecks& hooks = commits.hooks;
		const Json finding = Json::object({{"path", commits.pathOf("lib.php")}, {"line", 2},
			{"problem", "nothing calls beta()"}});
		const std::string blocking = hookChecks::verdict("BLOCK", Json::list({finding}));
		const auto commit = [&](const std::string& session) {
			return commitChecks::call(commits.commitOf("lib.php"), session);
		};

		hooks.reviewerSays(blocking);
		hooks.denies("a review that blocks holds the commit", GATE, commit("blocked"), "lib.php:2: nothing calls beta()");
		hooks.reviewerSays(hookChecks::verdict("PASS", Json::list(), Json::list({finding})));
		hooks.isQuiet("a warning does not", GATE, commit("warned"));
		const std::vector<std::pair<std::string, std::string>> outputs = {{"no output", ""},
			{"another verdict", hookChecks::verdict("MAYBE")}};
		for(const auto& [what, output] : outputs) {
			hooks.reviewerSays(output);
			hooks.isQuiet("a review with " + what + " is no review, and lets the commit through", GATE, commit(what));
		}
		test.same("which is logged", text::countOf(commits.skipLog(), "unreviewed: " + commits.pathOf("lib.php")), 2);

		hooks.reviewerSays(hookChecks::verdict("PASS"));
		hooks.isQuiet("a diff that passes", GATE, commit("again"));
		hooks.reviewerSays(blocking);
		hooks.isQuiet("is not reviewed again", GATE, commit("again"));
		commits.write("lib.php", LIBRARY + "function delta() { return 4; }\n");
		hooks.denies("until it changes", GATE, commit("again"), "nothing calls beta()");
	}

	void aDiffThatCannotBeRead(testCase& test) {
		const commitChecks commits = changedLibrary(test);
		const Json input = Json::object({{"dir", test.pathOf("no-repository")},
			{"args", Json::list({"commit", "-m", "x", "--", "a.php"})}});
		const Json elsewhere = commitChecks::call(input, "elsewhere");
		commits.hooks.denies("a diff that cannot be read holds the commit", GATE, elsewhere, "could not read the diff");
		commits.hooks.isQuiet("REVIEW_GATE=off lets it through", GATE, elsewhere, {{"REVIEW_GATE", "off"}});
		test.check("and is logged", text::contains(commits.skipLog(), "REVIEW_GATE=off  "), commits.skipLog());
	}

	const testGroup GROUP("hooks", {{"commands let through", commandsLetThrough},
		{"what is shown of a file", whatIsShownOfAFile},
		{"looking up with tools that are off", lookingUpWithToolsThatAreOff},
		{"commits of everything", commitsOfEverything}, {"commits of a part", commitsOfAPart},
		{"the question asked", theQuestionAsked},
		{"the tools of the reviewer", theToolsOfTheReviewer}, {"verdicts", verdicts},
		{"a diff that cannot be read", aDiffThatCannotBeRead}});
}
