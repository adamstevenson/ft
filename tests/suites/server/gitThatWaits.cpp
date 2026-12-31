// ft_git beside other work in the repository and beside its settings: the index lock, a commit that never ends, the
// revision of a shortlog, a program for diffs, names outside ASCII, keys in the config and options that only look as if
// they write.
#include "files.h"
#include "serverChecks.h"
#include "testEnvironment.h"

namespace {
	// ft_git kills a git that takes longer than 60 seconds, and gives it some time to end before that.
	constexpr double LONGEST_CALL = 90;

	// A repository on main with a server of its own, neither of which knows the settings of whoever runs the tests.
	class repository {
	public:
		explicit repository(testCase& test, const std::string& name = "repository")
			: test(test), folder(test.pathOf(name)), server(serverChecks::atHome(test)) {
			testEnvironment::set("HOME", test.folder());
			const programAnswer made = programAnswer::of({"git", "init", "-q", "-b", "main", folder});
			if(made.exit != 0) test.stop("cannot make a repository: " + made.all());
			run({"config", "user.name", "Ann"});
			run({"config", "user.email", "ann@example.org"});
		}

		void run(const Strings& words) const {
			Strings command = {"git", "-C", folder};
			command.insert(command.end(), words.begin(), words.end());
			const programAnswer answer = programAnswer::of(command);
			if(answer.exit != 0) test.stop("cannot set up: git " + text::join(" ", words) + ": " + answer.all());
		}

		std::string pathOf(const std::string& name) const { return folder + "/" + name; }

		// A file in a commit of its own.
		void commitFile(const std::string& name, const std::string& content) const {
			test.write(pathOf(name), content);
			run({"add", name});
			run({"commit", "-q", "-m", "Add " + name});
		}

		void commitAs(const std::string& author) const {
			run({"commit", "-q", "--allow-empty", "--author", author + " <" + author + "@example.org>", "-m", "By " + author});
		}

		mcpClient::reply call(const Strings& words) { return server.call("ft_git", argumentsFor(words)); }

		void ask(const Strings& words) { server.ask("ft_git", argumentsFor(words)); }

		// The answer to what was asked, however long git took.
		std::string lateAnswer() {
			const Json content = server.nextReply(LONGEST_CALL)["result"]["content"];
			if(content.size() == 0) return "no answer";
			return content.at(0)["text"].text();
		}

		void says(const std::string& label, const Strings& words, std::string_view expected) {
			const mcpClient::reply answer = call(words);
			test.check(label, answer.says(expected), answer.text);
		}

		void lacks(const std::string& label, const Strings& words, std::string_view unwanted) {
			const mcpClient::reply answer = call(words);
			test.check(label, answer.says("exit 0") && !answer.says(unwanted), answer.text);
		}

	private:
		testCase& test;
		std::string folder;
		mcpClient server;

		Json argumentsFor(const Strings& words) const { return Json::object({{"dir", folder}, {"args", words}}); }
	};

	void indexLeftAlone(testCase& test) {
		constexpr long long OTHER_TIME = 1700000000;
		repository git(test);
		git.commitFile("a.txt", "text\n");
		test.setTime(git.pathOf("a.txt"), OTHER_TIME);
		const std::string before = test.read(git.pathOf(".git/index"));
		git.says("git status finds nothing changed in a file with a new time", {"status"}, "nothing to commit");
		test.check("and does not lock the index to write that down",
			!before.empty() && test.read(git.pathOf(".git/index")) == before);
	}

	// Both take the 60 seconds, so they run beside each other. commit -a holds the lock while its hook runs; without -a git
	// has given it back by then, and the one the hook makes is nobody's.
	void commitsThatNeverEnd(testCase& test) {
		repository tidy(test, "tidy");
		tidy.commitFile("a.txt", "text\n");
		test.write(tidy.pathOf("a.txt"), "changed\n");
		test.write(tidy.pathOf(".git/hooks/pre-commit"), "#!/bin/sh\ncp .git/index.lock .git/held\nexec sleep 200\n", 0755);
		repository locked(test, "locked");
		test.write(locked.pathOf(".git/hooks/pre-commit"), "#!/bin/sh\ntouch .git/index.lock\nexec sleep 200\n", 0755);
		tidy.ask({"commit", "-a", "-m", "Change"});
		locked.ask({"commit", "--allow-empty", "-m", "Empty"});

		const std::string lock = tidy.pathOf(".git/index.lock");
		const std::string ended = tidy.lateAnswer();
		test.check("a commit whose hook never ends is killed", text::contains(ended, "KILLED after 60 seconds"), ended);
		test.check("it held the lock of the index", files::isFile(tidy.pathOf(".git/held")));
		test.check("and takes it away", !files::exists(lock) && !text::contains(ended, "index.lock"), ended);
		const std::string left = locked.lateAnswer();
		test.check("a lock that is left is named",
			text::contains(left, "KILLED after 60 seconds") && text::contains(left, "note: " + locked.pathOf(".git/index.lock")),
			left);
	}

	void shortlogOfARevision(testCase& test) {
		repository git(test);
		for(const std::string& author : Strings{"Bo", "Cy", "Di"}) git.commitAs(author);
		for(const Strings& limit : std::vector<Strings>{{"--since", "yesterday"}, {"--after", "yesterday"},
			{"--until", "tomorrow"}, {"--before", "tomorrow"}, {"--author", "example"}, {"--grep", "By"},
			{"--max-count", "5"}, {"--skip", "0"}, {"--date", "short"}, {"--group", "author"}}) {
			Strings words = {"shortlog", "-sn"};
			words.insert(words.end(), limit.begin(), limit.end());
			words.push_back("main~2");
			const mcpClient::reply answer = git.call(words);
			test.check("git " + text::join(" ", words) + " counts that revision only",
				answer.says("1\tBo") && !answer.says("Cy") && !answer.says("Di"), answer.text);
		}
		git.says("one without a revision still reads HEAD", {"shortlog", "-sn", "--since", "yesterday"}, "1\tDi");
		git.says("and so does one whose value has the name of a branch", {"shortlog", "-sn", "--grep", "main"}, "exit 0");
		git.lacks("a revision after -n is no value of it", {"shortlog", "-s", "-n", "main~2"}, "Cy");
		git.says("nor is one after --committer", {"shortlog", "-s", "--committer", "main~2"}, "1\tAnn");
	}

	void programForDiffs(testCase& test) {
		repository git(test);
		git.commitFile("a.txt", "text\n");
		test.write(git.pathOf("a.txt"), "changed\n");
		git.run({"config", "diff.external", "echo external; touch ran; :"});
		git.says("git diff shows the change itself", {"diff"}, "+changed");
		git.says("with options and paths too", {"diff", "HEAD", "--", "a.txt"}, "+changed");
		test.check("and starts no program for it", !files::exists(git.pathOf("ran")));
	}

	void namesOutsideAscii(testCase& test) {
		repository git(test);
		git.commitFile("é.txt", "text\n");
		git.says("git ls-files prints a name outside ASCII as it is", {"ls-files"}, "\né.txt");
		test.write(git.pathOf("é.txt"), "changed\n");
		git.says("so does status", {"status", "--short"}, " M é.txt");
		git.says("and diff", {"diff"}, "+++ b/é.txt");
		git.lacks("the setting for it is not listed as one of the repository", {"config", "--list"}, "quotepath");
	}

	void keysInTheConfig(testCase& test) {
		repository git(test);
		for(const std::string& name : Strings{"api-key", "access-key", "private-key", "apikey"}) {
			git.run({"config", "service." + name, "hunter2"});
			git.says("git config masks " + name, {"config", "service." + name}, "[masked]");
		}
		git.says("in a list too", {"config", "--list"}, "service.access-key=[masked]");
		git.lacks("each of them", {"config", "--list"}, "hunter2");
	}

	void optionsOfDiff(testCase& test) {
		repository git(test);
		git.commitFile("a.txt", "text\n");
		git.commitFile("b.txt", "text\n");
		test.write(git.pathOf("a.txt"), "changed\n");
		test.write(git.pathOf("b.txt"), "changed\n");
		test.write(git.pathOf("order"), "b.txt\na.txt\n");
		git.says("git diff takes another sign for a new line", {"diff", "--output-indicator-new=>"}, "\n>changed");
		git.says("and a file with the order of the names", {"diff", "--name-only", "-Oorder"}, "b.txt\na.txt");
		for(const Strings& words : std::vector<Strings>{{"diff", "--output=x"}, {"diff", "--output", "x"},
			{"grep", "-Otouch", "text"}, {"grep", "-O", "text"}}) {
			git.says("git " + text::join(" ", words) + " is still refused", words, "writes a file or runs a program");
		}
	}

	void brokenConfig(testCase& test) {
		repository git(test);
		test.append(git.pathOf(".git/config"), "[broken\n");
		const mcpClient::reply answer = git.call({"config", "user.name"});
		test.check("a config that cannot be read is not shown", answer.isError && answer.says("the config is not shown"),
			answer.text);
		test.check("and git's own words say where it is broken", answer.says("bad config line"), answer.text);
	}

	const testGroup GROUP("server", {{"git status beside other work", indexLeftAlone},
		{"git commits that never end", commitsThatNeverEnd}, {"git shortlog of a revision", shortlogOfARevision},
		{"a program for git diff", programForDiffs}, {"git and names outside ASCII", namesOutsideAscii},
		{"keys in git config", keysInTheConfig}, {"options of git diff", optionsOfDiff},
		{"a broken git config", brokenConfig}});
}
