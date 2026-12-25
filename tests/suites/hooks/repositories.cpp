// ft-hook's reviewGate in whatever folder, with whatever names and settings a repository has.
#include "commitChecks.h"

namespace {
	const std::string BEFORE = "<?php\necho 1;\n";
	const std::string AFTER = "<?php\necho 2;\n";
	const std::string SCRIPT = "#!/usr/bin/env php\n<?php\necho 1;\n";
	const Strings AWKWARD = {"[x].php", "a\ttab.js", "naïve.php", "two words.php"};
	const Strings PLAIN_COMMIT = {"commit", "-m", "x"};

	// Three files, staged for the first commit.
	commitChecks newRepository(testCase& test) {
		commitChecks commits(test, "nested");
		for(const char* name : {"main.php", "lib/in.php", "gone/old.php"}) commits.write(name, BEFORE);
		commits.git("git add -A");
		return commits;
	}

	// Two of them changed since, and one of the changes staged.
	commitChecks changedRepository(testCase& test) {
		commitChecks commits = newRepository(test);
		commits.git("git commit -q -m base");
		commits.write("main.php", AFTER);
		commits.write("lib/in.php", AFTER);
		commits.git("git add main.php");
		return commits;
	}

	// Files with awkward names, staged.
	commitChecks awkwardRepository(testCase& test) {
		commitChecks commits = newRepository(test);
		commits.git("git commit -q -m base");
		for(const std::string& name : AWKWARD) commits.write(name, "let a = 1;\n");
		commits.git("git add -A");
		return commits;
	}

	void theFolderOfTheCommit(testCase& test) {
		commitChecks first = newRepository(test);
		test.same("the first commit of a repository is reviewed", first.namesOf(first.inRepository(PLAIN_COMMIT)),
			"gone/old.php, lib/in.php, main.php");
		commitChecks commits = changedRepository(test);
		const std::string whole = "lib/in.php, main.php";
		const std::vector<std::pair<std::string, std::string>> commands = {
			{"commit -m x", "main.php"}, {"commit -am x", whole}, {"commit -m x -- ../main.php", "main.php"},
			{"commit -m x -- :/", whole}, {"commit -m x -- .", "lib/in.php"}, {"commit -m x -- in.php", "lib/in.php"},
			{"commit -m x -- " + commits.pathOf("main.php"), "main.php"}};
		for(const auto& [command, names] : commands) {
			const Json input = Json::object({{"dir", commits.pathOf("lib")}, {"args", text::split(" ", command)}});
			test.same("from a folder below: " + command, commits.namesOf(input), names);
		}
		test.same("from the top: commit -- :/", commits.namesOf(commits.commitOf(":/")), whole);
	}

	void theShapeOfTheCall(testCase& test) {
		commitChecks commits = changedRepository(test);
		const std::vector<std::pair<std::string, Json>> inputs = {
			{"args as JSON text", Json::object({{"dir", commits.path()}, {"args", R"( ["commit","-m","x"] )"}})},
			{"a number among args",
				Json::object({{"dir", commits.path()}, {"args", Json::list({"commit", "-m", 5, "main.php"})}})},
			{"a dir relative to base", Json::object({{"base", test.folder()}, {"dir", "nested"}, {"args", PLAIN_COMMIT}})},
			{"base alone", Json::object({{"base", commits.path()}, {"args", PLAIN_COMMIT}})}};
		for(const auto& [what, input] : inputs) {
			test.same("a commit is known with " + what, commits.namesOf(input), "main.php");
		}
		testEnvironment::set("TMPDIR", test.pathOf("none"));
		const std::string shown = commits.shownOf(commits.inRepository(PLAIN_COMMIT)).get(commits.pathOf("main.php"));
		test.check("a change is reviewed whole without a temporary folder", text::contains(shown, "+echo 2;"), shown);
	}

	void awkwardNames(testCase& test) {
		commitChecks commits = awkwardRepository(test);
		const std::string names = text::join(", ", AWKWARD);
		test.same("files are named as they are", commits.namesOf(commits.inRepository(PLAIN_COMMIT)), names);
		const Json fromBelow = Json::object({{"dir", commits.pathOf("lib")}, {"args", PLAIN_COMMIT}});
		for(const std::string setting : {"diff.noprefix true", "diff.mnemonicPrefix true", "color.diff always",
			"diff.external true", "diff.relative true"}) {
			commits.git("git config " + setting);
			test.same("with " + setting + " too", commits.namesOf(fromBelow), names);
			const std::string shown = commits.hooks.reviewed().get(commits.pathOf("two words.php"));
			test.check("and the diff is plain with " + setting, text::contains(shown, "\n+let a = 1;"), shown);
			commits.git("git config --unset " + text::split(" ", setting)[0]);
		}
	}

	void textThatGitHides(testCase& test) {
		commitChecks commits = awkwardRepository(test);
		commits.write(".gitattributes", "two* -diff\n");
		commits.git("git add -A");
		test.same("a file whose text git does not show costs no review", commits.namesOf(commits.inRepository(PLAIN_COMMIT)),
			text::join(", ", {AWKWARD[0], AWKWARD[1], AWKWARD[2]}));
		const std::string hidden = commits.pathOf("two words.php");
		test.check("and is logged as not reviewed", text::contains(commits.skipLog(),
			"not reviewed, as git shows only that it differs  " + commits.path() + "  " + hidden + "\n"), commits.skipLog());
		commits.hooks.reviewerSays(hookChecks::verdict("BLOCK"));
		test.same("stderr names it",
			commits.hooks.complaintOn({"reviewGate"}, commitChecks::call(commits.commitOf("two words.php"), "hidden")),
			"reviewGate: not reviewed, as git shows only that it differs: " + hidden + "\n");
		test.same("and without another file the reviewer is not asked", commits.hooks.prompt(), "");
	}

	void whatWasDeleted(testCase& test) {
		commitChecks commits = newRepository(test);
		const Json commit = commits.inRepository(PLAIN_COMMIT);
		commits.git("git commit -q -m base && git rm -q -r gone");
		test.same("a folder that was deleted held code", commits.namesOf(commits.commitOf("gone")), "gone/old.php");
		commits.git("git reset -q --hard");

		commits.write("runner", SCRIPT);
		commits.write("LICENSE", "Free for all.\n");
		commits.git("git add -A && git commit -q -m scripts && git rm -q runner LICENSE");
		test.same("a deleted script is known by the #! line it had", commits.namesOf(commit), "runner");
		commits.git("git reset -q --hard && rm runner LICENSE");
		test.same("also when it is gone from the disk alone", commits.namesOf(commits.inRepository({"commit", "-am", "x"})),
			"runner");
		commits.git("git reset -q --hard");
		commits.write("fresh", SCRIPT);
		commits.git("git add fresh && rm fresh");
		test.same("and when only the index has it", commits.namesOf(commit), "fresh");
	}

	const testGroup GROUP("hooks", {{"the folder of the commit", theFolderOfTheCommit},
		{"the shape of the call", theShapeOfTheCall},
		{"awkward names", awkwardNames}, {"text that git hides", textThatGitHides}, {"what was deleted", whatWasDeleted}});
}
