// ft git_status, and that no command runs a program that a repository's own config names.
#include "files.h"
#include "gitRepository.h"
#include "recordMode.h"
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"
#include "wallClock.h"

namespace {
	// Two files committed on main, which follows the branch base and is one commit ahead of it.
	gitRepository startedRepository(testCase& test) {
		const gitRepository repository("repo");
		test.write("repo/kept.txt", "one\n");
		test.write("repo/other.txt", "two\n");
		repository.git({"add", "kept.txt", "other.txt"});
		repository.commit("first");
		repository.git({"branch", "base"});
		repository.git({"branch", "--set-upstream-to=base"});
		test.write("repo/kept.txt", "one\nmore\n");
		repository.commit("second");
		return repository;
	}

	void changes(testCase& test) {
		const gitRepository repository = startedRepository(test);
		test.write("repo/other.txt", "stashed\n");
		repository.git({"stash", "-q"});
		test.write("repo/staged.txt", "new\n");
		repository.git({"add", "staged.txt"});
		test.write("repo/kept.txt", "changed\n");
		test.write("repo/loose.txt", "untracked\n");
		const programAnswer run = test.ft({"--relative-to", test.folder(), "git_status", test.pathOf("repo")},
			{.folder = "/"});
		test.check("git_status opens with branch, upstream distance and counts in one sentence", run.exit == 0
			&& run.verdict() == "repo: on main, 1 ahead of base; 1 staged, 1 unstaged, 1 untracked, 1 stash", run.all());
		test.check("git_status lists staged files apart and says to commit with an explicit pathspec",
			run.says("git commit -- <your files>")
			&& regex::matches("~^  added\\s+staged\\.txt  \\(written \\d+s ago\\)$~m", run.output), run.output);
		test.check("git_status lists unstaged and untracked files, each with how long ago it was written",
			regex::matches("~^unstaged \\(1\\)\\n  modified\\s+kept\\.txt  \\(written \\d+s ago\\)$~m", run.output)
			&& regex::matches("~^untracked \\(1\\)\\n  loose\\.txt  \\(written \\d+s ago\\)$~m", run.output), run.output);
		const recordedCall record = recordedCall::of(test, {"git_status", "repo"});
		test.check("git_status records path, area and change per file, and names each file",
			text::contains(record.data, "staged.txt\tstaged\tadded\n") && text::contains(record.data, "loose.txt\tuntracked\t")
			&& text::isOneOf(test.pathOf("repo/kept.txt"), record.files) && !text::contains(record.data, "stash"),
			record.printed);
	}

	void blankInName(testCase& test) {
		const gitRepository repository("ends in a blank ");
		test.write("ends in a blank /kept.txt", "one\n");
		repository.git({"add", "kept.txt"});
		repository.commit("first");
		test.write("ends in a blank /loose.txt", "x\n");
		test.answers("git_status of a folder whose name ends in a blank",
			test.ft({"git_status", "ends in a blank "}), 0, "1 untracked");
	}

	void conflict(testCase& test) {
		const gitRepository repository = startedRepository(test);
		repository.git({"checkout", "-q", "-b", "side"});
		test.write("repo/other.txt", "side\n");
		repository.commit("side");
		repository.git({"checkout", "-q", "main"});
		test.write("repo/other.txt", "main\n");
		repository.commit("main");
		repository.git({"merge", "-q", "side"});
		const programAnswer run = test.ft({"git_status", "repo"});
		test.check("git_status lists a merge conflict",
			regex::matches("~^conflicts \\(1\\)\\n  both modified\\s+other\\.txt  \\(written \\d+s ago\\)$~m", run.output),
			run.all());
		test.write("outside.txt", "x\n");
		const programAnswer outside = test.ft({"git_status", "outside.txt"});
		test.check("git_status outside a repository is an error that says so", outside.exit == 1
			&& outside.complains("not in a git repository"), outside.errors);
	}

	void fileMonitor(testCase& test) {
		const gitRepository repository = startedRepository(test);
		repository.git({"config", "core.fsmonitor", "touch " + text::shellQuoted(test.pathOf("monitor-ran")) + "; false"});
		for(const std::string& command : Strings{"git_status", "ls", "stat"}) {
			test.ft({command, "repo"});
			test.ft({command, "repo/kept.txt"});
			test.check(command + " does not run the program a repository names as its file monitor",
				!files::exists("monitor-ran"));
			files::removeFile("monitor-ran");
		}
	}

	// A repository with one commit of kept.txt. Every program its config is to name touches one marker file.
	gitRepository startedTrap(testCase& test, const std::string& folder) {
		const gitRepository repository(test.pathOf(folder));
		test.write(folder + "/kept.txt", "one\n");
		repository.git({"add", "kept.txt"});
		repository.commit("first");
		return repository;
	}

	std::string touchMarker(const testCase& test) {
		return "touch " + text::shellQuoted(test.pathOf("ran"));
	}

	// What git_status answered.
	std::string checkNothingRuns(testCase& test, const std::string& what) {
		std::string answers;
		std::string status;
		for(const std::string& command : Strings{"git_status", "ls", "stat"}) {
			const programAnswer run = test.ft({command, "trap"});
			answers += run.all();
			if(command == "git_status") status = run.all();
		}
		test.ft({"diff", "--git", "trap/kept.txt"});
		test.check("git_status, ls, stat and diff do not run " + what + " a repository names", !files::exists("ran"),
			answers);
		return status;
	}

	void filters(testCase& test) {
		constexpr long long A_WHILE_SECONDS = 60;
		startedTrap(test, "part");
		const gitRepository trap = startedTrap(test, "trap");
		trap.git({"submodule", "--quiet", "add", test.pathOf("part"), "part"});
		trap.git({"commit", "-q", "-m", "part"});
		const std::string filter = touchMarker(test) + "; cat";
		trap.git({"config", "extensions.worktreeConfig", "true"});
		trap.git({"config", "filter.a=b.clean", filter});
		trap.git({"config", "--worktree", "filter.own.clean", filter});
		trap.git({"config", "--worktree", "filter.own.required", "true"});
		trap.git({"-C", "part", "config", "filter.inner.clean", filter});
		test.write("trap/.gitattributes", "kept.txt filter=a=b\n.gitmodules filter=own\n");
		test.write("trap/part/.gitattributes", "* filter=inner\n");
		test.write("trap/kept.txt", "two\n");
		for(const std::string& file : Strings{"kept.txt", ".gitmodules", "part/kept.txt"}) {
			test.setTime("trap/" + file, wallClock::now() - A_WHILE_SECONDS);
		}
		const std::string answer = checkNothingRuns(test, "the filters");
		test.check("a file whose filter is left out still shows as modified", text::contains(answer, "1 unstaged")
			&& text::contains(answer, "kept.txt"), answer);
	}

	// A filter of the user's own config still runs, so a file it converts back to what git holds is unchanged.
	void ownFilter(testCase& test) {
		startedTrap(test, "trap");
		test.write("gitconfig", "[filter \"mine\"]\n\tclean = tr A-Z a-z\n");
		test.write("trap/.gitattributes", "kept.txt filter=mine\n");
		test.write("trap/kept.txt", "ONE\n");
		const programAnswer run = test.ft({"git_status", "trap"},
			{.environment = testEnvironment::with({{"GIT_CONFIG_GLOBAL", test.pathOf("gitconfig")}})});
		test.check("git_status runs a filter of the user's own config", run.exit == 0 && run.says("on main")
			&& !run.says("kept.txt"), run.all());
	}

	// A stash whose commit is signed, checked by a program of the repository's choice.
	void signedStash(testCase& test) {
		const gitRepository trap = startedTrap(test, "trap");
		test.write("commit", "tree " + trap.git({"rev-parse", "HEAD^{tree}"})
			+ "\nauthor t <t@example.test> 1700000000 +0000\ncommitter t <t@example.test> 1700000000 +0000\n"
			"gpgsig -----BEGIN PGP SIGNATURE-----\n \n abc\n -----END PGP SIGNATURE-----\n\nsigned\n");
		test.write("check", "#!/bin/sh\n" + touchMarker(test) + "\n", 0755);
		const std::string commit = trap.git({"hash-object", "-t", "commit", "-w", test.pathOf("commit")});
		trap.git({"update-ref", "--create-reflog", "-m", "signed", "refs/stash", commit});
		trap.git({"config", "gpg.program", test.pathOf("check")});
		trap.git({"config", "log.showSignature", "true"});
		const std::string answer = checkNothingRuns(test, "the signature check");
		test.check("git_status still counts a signed stash", text::contains(answer, "1 stash"), answer);
	}

	// A partial clone whose missing objects would come through a program.
	void missingObjects(testCase& test) {
		const gitRepository trap = startedTrap(test, "trap");
		test.write("trap/kept.txt", "two\n");
		const Strings missing = {trap.git({"rev-parse", "HEAD^{tree}"}), trap.git({"rev-parse", "HEAD:kept.txt"})};
		trap.git({"config", "core.repositoryFormatVersion", "1"});
		trap.git({"config", "extensions.partialClone", "origin"});
		trap.git({"config", "remote.origin.promisor", "true"});
		trap.git({"config", "remote.origin.url", "ext::sh -c touch% " + test.pathOf("ran")});
		trap.git({"config", "protocol.ext.allow", "always"});
		for(const std::string& hash : missing) {
			files::removeFile("trap/.git/objects/" + hash.substr(0, 2) + "/" + hash.substr(2));
		}
		checkNothingRuns(test, "the transport for missing objects");
	}

	const testGroup GROUP("unit", {{"git_status of changes", changes}, {"git_status of a blank in a name", blankInName},
		{"git_status of a conflict", conflict},
		{"git_status and a file monitor", fileMonitor}, {"git_status and filters", filters},
		{"git_status and the user's own filter", ownFilter}, {"git_status and a signed stash", signedStash},
		{"git_status and missing objects", missingObjects}});
}
