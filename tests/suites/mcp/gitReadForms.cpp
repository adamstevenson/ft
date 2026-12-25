// The forms in which ft_git reads: a shortlog that names no revision, and the short options that list tags and
// branches.
#include "mcpSuite.h"
#include "programAnswer.h"

namespace {
	using reply = mcpClient::reply;

	void commitOnTwoBranches(testCase& test) {
		const programAnswer made = programAnswer::ofShell("git init -q -b main && git config user.email t@example.com"
			" && mkdir src && echo one > src/a.txt && git add src && git -c user.name=Ann commit -q -m \"Add a\""
			" && git checkout -q -b side && git -c user.name=Bob commit -q --allow-empty -m \"Try b\""
			" && git checkout -q main && git -c user.name=Ann tag -a v1 -m \"First tag\"");
		if(made.exit != 0) test.stop("cannot make a repository: " + made.all());
	}

	reply gitCall(testCase& test, const Strings& arguments) {
		return mcpSuite::callTool("ft_git", Json::object({{"dir", test.folder()}, {"args", arguments}}));
	}

	void shortlogs(testCase& test) {
		commitOnTwoBranches(test);
		const std::vector<Strings> ofHead = {{"shortlog", "-sn"}, {"shortlog", "-s", "-n", "src"},
			{"shortlog", "-sn", "--no-merges", "--", "src"}, {"shortlog", "-sn", "--since=2.weeks"}};
		for(const Strings& words : ofHead) {
			const reply run = gitCall(test, words);
			test.check("ft_git " + text::join(" ", words) + " reads HEAD's history, as in a terminal",
				run.says("exit 0") && run.says("1\tAnn") && !run.says("Bob"), run.text);
		}
		reply run = gitCall(test, {"shortlog", "-s", "-n", "main..side"});
		test.check("a revision after -n is the one that is read", run.says("1\tBob") && !run.says("Ann"), run.text);
		run = gitCall(test, {"shortlog", "-sn", "--branches=sid*", "--not", "main"});
		test.check("so is one given by an option", run.says("1\tBob") && !run.says("Ann"), run.text);
		run = gitCall(test, {"shortlog", "-sn", "nosuch"});
		test.check("a revision that is not there is still an error",
			run.says("nosuch") && !run.says("exit 0"), run.text);
	}

	void clusters(testCase& test) {
		commitOnTwoBranches(test);
		for(const Strings& words : {Strings{"branch", "-av"}, Strings{"branch", "-avv"}, Strings{"branch", "-vva"}}) {
			const reply run = gitCall(test, words);
			test.check("ft_git " + text::join(" ", words) + " lists the branches",
				!run.isError && run.says("Add a") && run.says("Try b"), run.text);
		}
		reply run = gitCall(test, {"branch", "-avD", "side"});
		test.check("a letter that deletes is refused in a cluster too, with the options that list",
			run.isError && run.says("branch -D is not a listing option") && run.says("--list") && run.says("-a, --all"),
			run.text);
		run = gitCall(test, {"tag", "-na", "v2"});
		test.check("and so is tag -a", run.isError && run.says("tag -a is not a listing option"), run.text);
	}

	void tagLines(testCase& test) {
		commitOnTwoBranches(test);
		for(const Strings& words : {Strings{"tag", "-n3", "v*"}, Strings{"tag", "-n", "v1"},
			Strings{"tag", "-ln", "v*"}, Strings{"tag", "-ln3", "v*"}}) {
			const reply run = gitCall(test, words);
			test.check("ft_git " + text::join(" ", words) + " lists the tags with their lines",
				!run.isError && run.says("First tag"), run.text);
		}
		const reply run = gitCall(test, {"tag", "--sort=x", "v2"});
		test.check("a name beside an option that does not list is still refused",
			run.isError && run.says("would create a tag"), run.text);
	}

	const testGroup GROUP("mcp", {{"shortlog without a revision", shortlogs}, {"short options in one word", clusters},
		{"tags listed by -n", tagLines}});
}
