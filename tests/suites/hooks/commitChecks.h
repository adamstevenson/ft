#pragma once
#include "hookChecks.h"

#include <algorithm>
#include <string>

// A git repository of a test's own, and the commits in it that ft-hook's reviewGate is asked about.
class commitChecks {
public:
	const hookChecks hooks;

	commitChecks(testCase& test, const std::string& name)
		: hooks(test, {builtPrograms::path("ft-hook")}), test(test), folder(test.pathOf(name)) {
		test.makeFolder(name);
		git("git init -q && git config user.email t@t && git config user.name t");
	}

	const std::string& path() const { return folder; }
	std::string pathOf(const std::string& name) const { return folder + "/" + name; }

	void write(const std::string& name, const std::string& content) const { test.write(pathOf(name), content); }

	// A command line of git, or several, run in the repository.
	void git(const std::string& line) const {
		const programAnswer answer = programAnswer::ofShell(line, {.folder = folder});
		if(answer.exit != 0) test.stop(line + " failed: " + answer.all());
	}

	static Json call(const Json& input, const std::string& session) {
		return Json::object({{"session_id", session}, {"tool_name", "mcp__ftmcp__ft_git"}, {"tool_input", input}});
	}

	Json inRepository(const Strings& arguments) const {
		return Json::object({{"dir", folder}, {"args", arguments}});
	}

	Json commitOf(const std::string& name) const {
		return inRepository({"commit", "-m", "x", "--", name});
	}

	// What the reviewer is shown of a commit it passes, by the files' paths; the gate's own answer when it gives one.
	orderedMap<std::string, std::string> shownOf(const Json& input) {
		sessions++;
		hooks.reviewerSays(hookChecks::verdict("PASS"));
		const Json answer = hooks.answerTo({"reviewGate"}, call(input, "commit-" + std::to_string(sessions)));
		if(!answer.isNull()) return {{"answer", answer.plain()}};
		return hooks.reviewed();
	}

	// The files among them, in order and less the folder: "a.php, lib/b.php".
	std::string namesOf(const Json& input) {
		Strings names;
		for(const std::string& shown : shownOf(input).keys()) names.push_back(text::replace(folder + "/", "", shown));
		std::sort(names.begin(), names.end());
		return text::join(", ", names);
	}

	std::string skipLog() const { return test.read("home/.claude/review-gate-skips.log"); }

private:
	testCase& test;
	std::string folder;
	int sessions = 0;
};
