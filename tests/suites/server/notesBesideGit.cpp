// The notes beside an ft_git answer where git's output or the repository is unusual: colours, columns, tags with the name
// of a branch, no commit yet, long lists, and commits whose text is empty or several lines long.
#include "serverChecks.h"
#include "testEnvironment.h"

namespace {
	const std::string TRACE = "trace";

	// A repository on main with one commit, and a server that writes down each git command a note asks.
	class repository {
	public:
		explicit repository(testCase& test) : test(test), folder(test.pathOf("repository")),
			server(serverChecks::atHome(test, {{"GIT_TRACE", test.pathOf(TRACE)}})) {
			testEnvironment::set("HOME", test.folder());
			const programAnswer made = programAnswer::of({"git", "init", "-q", "-b", "main", folder});
			if(made.exit != 0) test.stop("cannot make a repository: " + made.all());
			run({"config", "user.name", "Ann"});
			run({"config", "user.email", "ann@example.org"});
			commit("Base");
		}

		// What git prints when the test runs it.
		std::string run(const Strings& words) const {
			Strings command = {"git", "-C", folder};
			command.insert(command.end(), words.begin(), words.end());
			const programAnswer answer = programAnswer::of(command);
			if(answer.exit != 0) test.stop("cannot set up: git " + text::join(" ", words) + ": " + answer.all());
			return text::trim(answer.output);
		}

		// A new commit's short hash.
		std::string commit(const std::string& message) const {
			run({"commit", "-q", "--allow-empty", "-m", message});
			return run({"rev-parse", "--short", "HEAD"});
		}

		// A branch with one commit that main lacks; its short hash.
		std::string branch(const std::string& name, const std::string& message) const {
			run({"checkout", "-q", "-b", name, "main"});
			const std::string hash = commit(message);
			run({"checkout", "-q", "main"});
			return hash;
		}

		mcpClient::reply callIn(const std::string& place, const Strings& arguments) {
			return server.call("ft_git", Json::object({{"dir", place}, {"args", arguments}}));
		}

		mcpClient::reply call(const Strings& arguments) { return callIn(folder, arguments); }

		void says(const std::string& label, const Strings& arguments, std::string_view words) {
			const mcpClient::reply answer = call(arguments);
			test.check(label, !answer.isError && answer.says(words), answer.text);
		}

		void lacks(const std::string& label, const Strings& arguments, std::string_view words) {
			const mcpClient::reply answer = call(arguments);
			test.check(label, !answer.isError && !answer.says(words), answer.text);
		}

		// The git commands that the note of this call asked, a line each.
		std::string asked(const Strings& arguments) {
			test.write(TRACE, "");
			const mcpClient::reply answer = call(arguments);
			if(answer.isError) test.stop("the call failed: " + answer.text);
			return test.read(TRACE);
		}

	private:
		testCase& test;
		std::string folder;
		mcpClient server;
	};

	const std::string BOTH = "note: of these, merged into main (HEAD): merged/one; not merged: open/one";

	void branchListings(testCase& test) {
		repository git(test);
		git.run({"branch", "merged/one"});
		git.branch("open/one", "Move a -> b");
		git.says("a branch list with colours is read without them", {"branch", "--color"}, BOTH);
		git.says("a subject with an arrow in it drops no branch", {"branch", "-v"}, BOTH);
		git.run({"config", "color.ui", "always"});
		git.says("colours of the config are taken off too", {"branch"}, BOTH);
		git.says("and those of a list with subjects", {"branch", "-v"}, BOTH);
		git.run({"config", "--unset", "color.ui"});

		git.run({"update-ref", "refs/remotes/origin/main", "main"});
		git.run({"symbolic-ref", "refs/remotes/origin/HEAD", "refs/remotes/origin/main"});
		const std::string remote = "note: of these, merged into main (HEAD): merged/one, origin/main; not merged: open/one";
		git.says("a symbolic ref is no branch of its own", {"branch", "-a"}, remote);
		git.says("nor is it in a list with subjects", {"branch", "-a", "-v"}, remote);
	}

	void columns(testCase& test) {
		repository git(test);
		git.run({"branch", "merged/one"});
		git.branch("open/one", "Open");
		git.lacks("a list in columns gets no note", {"branch", "--column"}, "of these");
		git.says("one that asks for columns and has a branch on each line does", {"branch", "--column=plain"}, BOTH);
		for(const std::string setting : {"column.ui", "column.branch"}) {
			git.run({"config", setting, "always"});
			git.lacks("nor does one in the columns of " + setting, {"branch"}, "of these");
			git.says("without columns it does, whatever " + setting + " says", {"branch", "--no-column"}, BOTH);
			git.says("and so does a list with subjects, which has none", {"branch", "-v"}, BOTH);
			git.run({"config", "--unset", setting});
		}
		git.run({"checkout", "-q", "--detach"});
		git.lacks("a detached HEAD in columns hides no branch beside it", {"branch", "--column"}, "of these");
		git.says("a detached HEAD is named as before", {"branch"},
			"note: of these, merged into HEAD (HEAD): main, merged/one; not merged: open/one");
	}

	void bodies(testCase& test) {
		repository git(test);
		const std::string bare = git.commit("No body");
		const std::string twoLines = git.commit("Two lines\n\nfirst\nsecond");
		const std::string oneLine = git.commit("One line\n\nthird");
		const std::string other = git.commit("Another\n\nfourth");
		const std::string apart = git.commit("Two paragraphs\n\nfifth\n\nsixth");
		const std::string order = "note: 2 commits named, answered in that order: ";
		const std::string advice = "; add %h to the format to tag each";
		git.says("lines that may belong to one commit are tied to none", {"show", "-s", "--format=%b", bare, twoLines},
			order + bare + ", " + twoLines + advice);
		git.says("nor are the paragraphs of one", {"show", "-s", "--format=%b", apart, bare},
			order + apart + ", " + bare + advice);
		git.says("whatever stands between the commits", {"show", "-s", "--format=format:%b", apart, bare},
			order + apart + ", " + bare + advice);
		git.says("bodies of one line each are tied to their commits", {"show", "-s", "--format=%b", oneLine, other},
			order + oneLine + " = third; " + other + " = fourth");
		git.says("and so are subjects", {"show", "-s", "--format=%s", bare, twoLines},
			order + bare + " = No body; " + twoLines + " = Two lines");
	}

	void unreadableHead(testCase& test) {
		repository git(test);
		git.branch("open/one", "Open");
		const std::string bare = test.pathOf("bare.git");
		git.run({"clone", "-q", "--bare", ".", bare});
		const mcpClient::reply listed = git.callIn(bare, {"branch"});
		test.check("a bare repository, which no note reads, gets none",
			!listed.isError && listed.says("open/one") && !listed.says("of these"), listed.text);
		git.run({"checkout", "-q", "--orphan", "fresh"});
		git.lacks("nor does a branch without a commit", {"branch"}, "of these");
		git.lacks("nor a read of --all from it", {"log", "--all", "--oneline"}, "--all also reads");
	}

	void tagsNamedAsBranches(testCase& test) {
		repository git(test);
		git.run({"branch", "merged/one"});
		git.branch("open/one", "Open");
		for(const std::string name : {"main", "merged/one", "open/one"}) git.run({"tag", name});
		git.says("a branch with the name of a tag is known by its own name", {"branch"}, BOTH);
		git.says("beside --all too", {"rev-list", "--all"}, "note: --all also reads 1 commit not reachable from main (HEAD), "
			"on branches not merged into it: open/one; name a branch");
	}

	void manyBranches(testCase& test) {
		repository git(test);
		git.branch("open/00", "Open");
		for(int number = 1; number < 25; number++) git.run({"branch", text::format("open/%02d", number), "open/00"});
		git.says("a long list of branches is counted and cut", {"branch"}, "merged into main (HEAD): none; not merged (25): "
			"open/00, ");
		git.says("and says how many it leaves out", {"branch"}, "open/19 and 5 more");
		git.says("beside --all too", {"rev-list", "--all"}, "on branches not merged into it (25): open/00, ");
		git.lacks("several rows of columns get no note", {"branch", "--column"}, "of these");
		git.says("which says it as well", {"rev-list", "--all"}, "open/19 and 5 more; name a branch");
	}

	void revisionsOfALog(testCase& test) {
		repository git(test);
		const std::string older = git.commit("Older");
		const std::string newer = git.commit("Newer");
		const std::string note = "note: main contains " + older + ", so this log starts at " + newer + " Newer";
		git.says("a log of a commit and its branch says where it starts", {"log", "-1", "--format=%an", "main", older}, note);
		git.lacks("one that walks no history does not", {"log", "-1", "--format=%an", "--no-walk=unsorted", "main", older},
			"this log starts at");
		for(const std::string option : {"--glob=refs/heads/*", "--branches=ma*"}) {
			git.lacks("nor one that " + option + " adds to", {"log", "-1", "--format=%an", option, "main", older},
				"this log starts at");
		}
	}

	void negatedAll(testCase& test) {
		repository git(test);
		git.branch("open/one", "Open");
		const std::string words = "--all also reads";
		git.lacks("--all after --not reads nothing more", {"rev-list", "main", "--not", "--all"}, words);
		git.lacks("nor does it in a log", {"log", "main", "--not", "--all"}, words);
		git.lacks("nor does a file with that name", {"rev-list", "main", "--", "--all"}, words);
		git.says("a second --not turns it back", {"rev-list", "--not", "--not", "--all"}, words);
		git.says("one after it changes nothing", {"rev-list", "--all", "--not", "main"}, words);
	}

	void questionsAsked(testCase& test) {
		repository git(test);
		const std::string older = git.commit("Older");
		git.commit("Newer");
		git.branch("open/one", "Open");
		git.branch("open/two", "Open too");
		const std::string second = "--no-graph";
		std::string asked = git.asked({"log", "-1", "--format=%an", "main", older});
		test.check("a log of a commit and its branch is read again for its start", text::contains(asked, second), asked);
		asked = git.asked({"log", "-1", "--format=%an", "open/one", "open/two"});
		test.check("one of branches that do not hold each other is not", text::contains(asked, "merge-base")
			&& !text::contains(asked, second), asked);
		asked = git.asked({"log", "-1", "--format=%an", "--author=nobody", "main", older});
		test.check("an empty log asks nothing", asked.empty(), asked);
	}

	const testGroup GROUP("server", {{"the note of a branch list", branchListings}, {"branches in columns", columns},
		{"bodies of several commits", bodies}, {"notes without a HEAD to read", unreadableHead},
		{"tags with the names of branches", tagsNamedAsBranches}, {"notes of many branches", manyBranches},
		{"the revisions of a log", revisionsOfALog}, {"--all after --not", negatedAll},
		{"what the note of a log asks", questionsAsked}});
}
