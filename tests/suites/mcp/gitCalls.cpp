// ft_git, the narrow face of git: which commands it runs, and which it refuses as they rewrite or discard work.
#include "mcpSuite.h"
#include "wallClock.h"

namespace {
	using mcpSuite::callTool;
	using reply = mcpClient::reply;

	// git run by the test itself in the current folder.
	std::string git(const Strings& arguments) {
		Strings command = {"git"};
		command.insert(command.end(), arguments.begin(), arguments.end());
		return programAnswer::of(command).output;
	}

	// The test's folder as a repository that has no commit yet.
	void makeRepository(testCase& test) {
		const programAnswer made = programAnswer::ofShell(
			"git init -q && git config user.email t@example.com && git config user.name tester");
		if(made.exit != 0) test.stop("cannot make a repository: " + made.all());
	}

	void commitFile(testCase& test) {
		makeRepository(test);
		test.write("a.txt", "one\n");
		const programAnswer made = programAnswer::ofShell("git add a.txt && git commit -q -m \"Add a\"");
		if(made.exit != 0) test.stop("cannot commit: " + made.all());
	}

	reply gitCall(const std::string& folder, const Strings& arguments) {
		return callTool("ft_git", Json::object({{"dir", folder}, {"args", arguments}}));
	}

	void commits(testCase& test) {
		const std::string& repository = test.folder();
		makeRepository(test);
		test.write("a.txt", "one\n");
		reply run = gitCall(repository, {"status", "--short"});
		test.check("ft_git status runs in the repository",
			!run.isError && run.says("exit 0") && run.says("?? a.txt"), run.text);
		gitCall(repository, {"add", "a.txt"});
		run = gitCall(repository, {"commit", "-q", "-m", "Add a\n\nTwo-line body, no quoting needed"});
		test.check("ft_git commits with a multi-line message as one argv token",
			!run.isError && run.says("exit 0"), run.text);
		run = gitCall(repository, {"log", "-1", "--format=%B"});
		test.check("ft_git log shows the commit body intact", run.says("Two-line body"), run.text);
		run = gitCall(repository, {"push"});
		test.check("ft_git refuses push and names the allowed commands",
			run.isError && run.says("not available") && run.says("commit"), run.text);
		run = gitCall(repository, {"diff", "--output=/tmp/x"});
		test.check("ft_git refuses --output", run.isError && run.says("--output"), run.text);
	}

	void editors(testCase& test) {
		commitFile(test);
		git({"config", "core.editor", "sleep 20; true"});
		const double started = wallClock::preciseNow();
		const reply run = gitCall(test.folder(), {"commit", "--allow-empty", "-m", "More", "-e"});
		test.check("a commit that asks for an editor beside its message fails at once",
			!run.says("exit 0") && run.says("editor") && wallClock::preciseNow() - started < 10, run.text);
	}

	void folders(testCase& test) {
		// Another folder than the one the servers run in, unless one is told otherwise.
		const std::string repository = mcpSuite::committedRepository(test, "<?php\n");
		const std::string base = test.pathOf("base");
		test.makeFolder("base");
		test.makeLink(repository, "base/repo");
		const Json subject = Json::list({"log", "-1", "--format=%s"});
		reply run = callTool("ft_git", Json::object({{"dir", "repo"}, {"base", base}, {"args", subject}}));
		test.check("ft_git resolves a relative dir against base", !run.isError && run.says("Add the cart"), run.text);
		run = callTool("ft_git", Json::object({{"dir", "no-such-repo"}, {"base", base}, {"args", Json::list({"status"})}}));
		test.check("ft_git names where a relative dir it cannot find was looked for",
			run.isError && run.says("no such directory: " + base + "/no-such-repo"), run.text);
		run = callTool("ft_git", Json::object({{"base", repository}, {"args", subject}}));
		test.check("ft_git with no dir runs in base", !run.isError && run.says("Add the cart"), run.text);
		run = mcpSuite::callPipe(Json::list({Json::object({{"tool", "git"}, {"args", subject}})}), repository);
		test.check("an ft_pipe git step with no dir runs in the pipe's base",
			!run.isError && run.says("Add the cart"), run.text);
		const mcpSuite::session session = mcpSuite::stdioSession(
			{mcpSuite::callLine(1, "ft_git", Json::object({{"dir", "repo"}, {"args", subject}}))}, base);
		test.check("ft_git over stdio resolves a relative dir against the session directory",
			text::contains(session.lines[0], "Add the cart"), text::join("\n", session.lines));
	}

	void readers(testCase& test) {
		commitFile(test);
		const std::vector<Strings> readers = {{"shortlog", "-sn", "HEAD"}, {"rev-list", "--count", "HEAD"},
			{"cat-file", "-t", "HEAD"}, {"for-each-ref"}, {"merge-base", "HEAD", "HEAD"}, {"ls-files"}, {"ls-tree", "HEAD"},
			{"describe", "--always"}, {"name-rev", "HEAD"}, {"grep", "one"}, {"tag"}, {"tag", "-l", "v*"}, {"branch"},
			{"branch", "-v"}, {"branch", "--list", "ma*"}, {"branch", "--contains", "HEAD"}};
		Strings failed;
		for(const Strings& reader : readers) {
			const reply run = gitCall(test.folder(), reader);
			if(run.isError || !run.says("exit 0")) failed.push_back(text::join(" ", reader) + ": " + run.text);
		}
		test.check("ft_git runs every reading command, and tag and branch in list form",
			failed.empty(), text::join("\n", failed));

		reply run = mcpSuite::callPipe(Json::list({
			Json::object({{"tool", "git"}, {"dir", test.folder()}, {"args", Json::list({"shortlog", "-sn", "HEAD"})}}),
			Json::object({{"tool", "grep"}, {"pipe", "text"}, {"pattern", "tester"}})}));
		test.check("ft_pipe runs git shortlog, a reading command, as a step", !run.isError && run.says("tester"), run.text);
		run = mcpSuite::callPipe(Json::list({
			Json::object({{"tool", "git"}, {"dir", test.folder()}, {"args", Json::list({"branch", "x"})}})}));
		test.check("ft_pipe refuses git branch with a name", run.isError && run.says("would create a branch"), run.text);
	}

	void namesNotMade(testCase& test) {
		commitFile(test);
		reply run = gitCall(test.folder(), {"tag", "v9"});
		test.check("ft_git refuses tag with a name, which would create one",
			run.isError && run.says("only to list") && git({"tag"}).empty(), run.text);
		run = gitCall(test.folder(), {"branch", "x"});
		test.check("ft_git refuses branch with a name, which would create one",
			run.isError && run.says("would create a branch"), run.text);
		run = gitCall(test.folder(), {"branch", "-D", "x"});
		test.check("ft_git refuses branch -D, a deleting option",
			run.isError && run.says("-D is not a listing option"), run.text);
	}

	long long commitCount() {
		return text::toInteger(git({"rev-list", "--count", "HEAD"}));
	}

	// commit runs only in the forms that neither rewrite history nor hang on an editor.
	void commitForms(testCase& test) {
		commitFile(test);
		const std::string& repository = test.folder();
		reply run = gitCall(repository, {"commit", "--amend", "-m", "Rewritten"});
		test.check("ft_git refuses commit --amend, which rewrites history", run.isError && run.says("rewrites history")
			&& commitCount() == 1 && text::startsWith(git({"log", "-1", "--format=%s"}), "Add a"), run.text);
		run = gitCall(repository, {"commit", "--am", "--no-edit"});
		test.check("ft_git refuses --am, an abbreviation git takes for --amend",
			run.isError && run.says("git commit --am amends"), run.text);
		run = gitCall(repository, {"commit", "-m", "--amend"});
		test.check("ft_git reads a message of --amend as the message, not as the option",
			!run.isError || !run.says("rewrites history"), run.text);

		test.write("b.txt", "two\n");
		git({"add", "b.txt"});
		run = gitCall(repository, {"commit", "-q"});
		test.check("ft_git refuses a commit with no message, which would wait on an editor, and names the fix", run.isError
			&& run.says("opens an editor") && run.says("add -m \"message\"") && commitCount() == 1, run.text);
		test.write("a.txt", "one\nmore\n");
		run = gitCall(repository, {"commit", "-qam", "Add b, change a"});
		test.check("ft_git commits with the message in a cluster such as -qam",
			!run.isError && run.says("exit 0") && commitCount() == 2, run.text);
	}

	// restore runs only in the form that discards no work.
	void restoreForms(testCase& test) {
		commitFile(test);
		const std::string edited = "one\nedited\n";
		test.write("a.txt", edited);
		reply run = gitCall(test.folder(), {"restore", "a.txt"});
		test.check("ft_git refuses restore without --staged, which discards uncommitted work, and names unstaging",
			run.isError
			&& run.says("discards uncommitted work") && run.says("restore --staged <path>") && test.read("a.txt") == edited,
			run.text);
		git({"add", "a.txt"});
		run = gitCall(test.folder(), {"restore", "--staged", "a.txt"});
		const std::string unstaged = git({"status", "--short"});
		test.check("ft_git restore --staged unstages and keeps the edit", !run.isError && run.says("exit 0")
			&& text::contains(unstaged, " M a.txt") && test.read("a.txt") == edited, run.text + unstaged);
		const std::vector<Strings> restoringBoth = {{"restore", "--staged", "--worktree", "a.txt"},
			{"restore", "-SW", "a.txt"}};
		for(const Strings& both : restoringBoth) {
			run = gitCall(test.folder(), both);
			test.check("ft_git refuses " + text::join(" ", both) + ", which overwrites the worktree copy",
				run.isError && run.says("discarding uncommitted work") && test.read("a.txt") == edited, run.text);
		}
	}

	const testGroup GROUP("mcp", {{"commits by ft_git", commits}, {"editors of git", editors},
		{"folders of ft_git", folders},
		{"reading commands of git", readers},
		{"tags and branches not made", namesNotMade}, {"forms of commit", commitForms}, {"forms of restore", restoreForms}});
}
