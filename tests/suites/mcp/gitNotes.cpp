// The notes ft_git adds to what git printed: what a commit would take, and what a list or a read covers.
#include "mcpSuite.h"

namespace {
	using mcpSuite::callTool;
	using reply = mcpClient::reply;

	std::string shell(testCase& test, const std::string& line) {
		const programAnswer answer = programAnswer::ofShell(line);
		if(answer.exit != 0) test.stop("cannot set up: " + line + ": " + answer.all());
		return text::trim(answer.output);
	}

	reply gitCall(testCase& test, const Strings& arguments) {
		return callTool("ft_git", Json::object({{"dir", test.folder()}, {"args", arguments}}));
	}

	// The raw XY columns of status --short are easy to misread, so the staged paths are also named in words.
	void stagedPaths(testCase& test) {
		for(const std::string tracked : {"staged/a", "staged/b", "staged/src/legacy.js"}) test.write(tracked, "one\n");
		shell(test, "cd staged && git init -q && git config user.email t@example.com && git config user.name tester"
			" && git add -A && git commit -q -m base");
		test.write("staged/a", "two\n");
		test.write("staged/b", "two\n");
		test.write("staged/c", "new\n");
		shell(test, "cd staged && git add b c && git rm -q src/legacy.js");
		test.write("staged/b", "three\n");
		const auto status = [&test](const Strings& options) {
			Json arguments = Json::list({"status"});
			for(const std::string& option : options) arguments.push(option);
			return callTool("ft_git", Json::object({{"dir", test.pathOf("staged")}, {"args", arguments}}));
		};
		const std::string named = "staged for a plain commit (3): modified b, added c, deleted src/legacy.js";
		reply run = status({"--short"});
		test.check("ft_git status --short keeps the raw lines and names what a plain commit takes, deletions included",
			!run.isError
			&& run.says(" M a\nMM b\nA  c\nD  src/legacy.js\n") && run.says("note: " + named), run.text);
		run = status({"-sb"});
		test.check("ft_git status -sb names the staged paths too, past the branch line",
			run.says("staged for a plain commit (3)"), run.text);
		for(const Strings& ended : std::vector<Strings>{{"-sz"}, {"-zs"}, {"--porcelain", "-z"}}) {
			run = status(ended);
			test.check("ft_git status " + text::join(" ", ended) + " (NUL-separated) adds no staged line",
				!run.isError && !run.says("staged for"), run.text);
		}
		const mcpSuite::session session = mcpSuite::stdioSession({mcpSuite::callLine(1, "ft_git",
			Json::object({{"dir", "staged"}, {"args", Json::list({"status", "--short"})}}))});
		const std::string lines = text::join("\n", session.lines);
		test.check("ft_git over stdio names the staged paths after a short status", text::contains(lines, named), lines);
		run = status({});
		test.check("ft_git long status adds no staged line", !run.says("staged for a plain commit"), run.text);
	}

	void nothingStaged(testCase& test) {
		shell(test, "git init -q && git config user.email t@example.com && git config user.name tester"
			" && echo one > a.txt && git add a.txt && git commit -q -m \"Add a\" && echo edited > a.txt");
		const reply run = gitCall(test, {"status", "--porcelain"});
		test.check("ft_git porcelain status with nothing staged adds nothing",
			!run.isError && run.says(" M a.txt") && !run.says("staged for"), run.text);
	}

	void cutStatus(testCase& test) {
		// 600 lines of 42 bytes run past the 20000 bytes of output that a reply holds.
		constexpr int FILES = 600;
		for(int index = 0; index < FILES; index++) {
			test.write(text::format("staged-file-with-a-long-name-%05d.txt", index), "x\n");
		}
		shell(test, "git init -q && git add -A");
		const reply run = gitCall(test, {"status", "--short"});
		test.check("ft_git short status cut at the output cap adds no staged line, which would read as complete",
			!run.isError && run.says("output truncated") && !run.says("staged for"), text::part(run.text, -300));
	}

	// main, release/2.0 merged into it, and feature/limiter with two commits that are not.
	void makeBranches(testCase& test) {
		shell(test, "git init -q -b main && git config user.email t@example.com && git config user.name Lena"
			" && echo a > a && git add a && git commit -q -m base && git branch release/2.0"
			" && git checkout -q -b feature/limiter"
			" && echo b > b && git add b && git commit -q -m \"Add limiter\" && git checkout -q release/2.0"
			" && echo c > c && git add c && git commit -q -m fix && git checkout -q main && git merge -q --no-edit release/2.0"
			" && git checkout -q feature/limiter && echo d > d && git add d && git -c user.name=Owen commit -q -m more"
			" && git checkout -q main");
	}

	// What a branch list or an --all read covers against HEAD's history.
	void coverage(testCase& test) {
		makeBranches(test);
		reply run = gitCall(test, {"branch", "-a"});
		test.check("a branch list names which branches are merged into HEAD and which are not", !run.isError
			&& run.says("note: of these, merged into main (HEAD): release/2.0; not merged: feature/limiter"), run.text);
		run = gitCall(test, {"branch", "--no-merged", "main"});
		test.check("a branch list already filtered by merge gets no merged note",
			!run.isError && !run.says("of these"), run.text);
		run = gitCall(test, {"shortlog", "-sn", "--all"});
		test.check("shortlog --all names the commits it reads from outside HEAD and their branches", !run.isError
			&& run.says("note: --all also reads 2 commits not reachable from main (HEAD), on branches not merged into it:"
				" feature/limiter; name a branch in place of --all"), run.text);
		run = gitCall(test, {"shortlog", "-sn", "main"});
		test.check("a read of main alone gets no --all note", !run.isError && !run.says("--all also reads"), run.text);
	}

	void commitsNamed(testCase& test) {
		makeBranches(test);
		const std::string onMain = shell(test, "git rev-parse --short main");
		const std::string onFeature = shell(test, "git rev-parse --short feature/limiter");
		reply run = gitCall(test, {"show", "-s", "--format=%s", "main", "feature/limiter"});
		test.check("show of several commits with a hashless format pairs each commit with its line", !run.isError
			&& run.says("note: 2 commits named, answered in that order: " + onMain + " = fix")
			&& run.says("; " + onFeature + " = more"), run.text);
		run = gitCall(test, {"show", "-s", "--format=%h %s", "main", "feature/limiter"});
		test.check("a format that prints the hash gets no pairing note",
			!run.isError && !run.says("commits named"), run.text);
	}

	const testGroup GROUP("mcp", {{"staged paths in words", stagedPaths}, {"a status with nothing staged", nothingStaged},
		{"a status that is cut", cutStatus}, {"what a branch list covers", coverage},
		{"several commits shown", commitsNamed}});
}
