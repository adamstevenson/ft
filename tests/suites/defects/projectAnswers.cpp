// ft git_status of odd names and settings, and a # in the name of a TAP test.
#include "process.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	void makeRepository(const testCase& test) {
		process::run({.command = {"git", "init", "-q", "-b", "main", test.pathOf("repo")}});
	}

	void namesOverLines(testCase& test) {
		makeRepository(test);
		test.write("repo/two\nlines", "1");
		test.write("repo/a\ttab", "1");
		const programAnswer run = test.ft({"git_status", "repo"});
		test.check("git_status keeps a name with a line break on one line", run.says("  two\\nlines  (written "),
			run.all());
		const std::string data = test.ft({"--records", "git_status", "repo"}).json()["data"].text();
		test.same("and its data has three fields to a line", data,
			"a tab\tuntracked\tnew\ntwo\\nlines\tuntracked\tnew\n");
	}

	void hiddenUntracked(testCase& test) {
		makeRepository(test);
		process::run({.command = {"git", "-C", test.pathOf("repo"), "config", "status.showUntrackedFiles", "no"}});
		test.write("repo/left.txt", "1");
		test.answers("git_status lists untracked files though the config hides them",
			test.ft({"git_status", "repo"}), 0, "1 untracked");
	}

	void foreignRepository(testCase& test) {
		makeRepository(test);
		testEnvironment::set("GIT_TEST_ASSUME_DIFFERENT_OWNER", "1");
		test.answers("git_status gives git's reason for a repository it does not read",
			test.ft({"git_status", "repo"}), 1, "dubious ownership");
		testEnvironment::unset("GIT_TEST_ASSUME_DIFFERENT_OWNER");
		test.makeFolder("plain");
		testEnvironment::set("GIT_CEILING_DIRECTORIES", test.folder());
		test.answers("and says when there is none", test.ft({"git_status", "plain"}), 1, "is not in a git repository");
	}

	void numbersInTapNames(testCase& test) {
		test.write("tap.txt", "TAP version 13\nok 1 - a\nnot ok 2 - handles issue #12\n"
			"not ok 3 - handles issue #34 # time=2ms\nnot ok 4 - an escaped \\# SKIP\n1..4\n");
		const programAnswer run = test.ft({"test", "sh", "-c", "cat tap.txt; exit 1"});
		test.check("test keeps a # in the names of TAP tests", text::startsWith(run.output, "1 passed, 3 failed in")
			&& run.says("handles issue #12\n") && run.says("handles issue #34\n")
			&& run.says("an escaped # SKIP\n"), run.all());
	}

	const testGroup GROUP("defects", {{"names over two lines", namesOverLines},
		{"untracked files hidden", hiddenUntracked}, {"a repository of another user", foreignRepository},
		{"a # in TAP names", numbersInTapNames}});
}
