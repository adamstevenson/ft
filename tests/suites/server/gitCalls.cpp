// ft_git: what it refuses as a write, how it reads its words, the secrets it masks and what it says of a log.
#include "serverChecks.h"
#include "testEnvironment.h"

using serverChecks::atHome;

namespace {
	// A repository with a server that reads it, neither of which knows the settings of whoever runs the tests.
	class repository {
	public:
		explicit repository(testCase& test) : folder(test.pathOf("repository")), server(atHome(test)) {
			testEnvironment::set("HOME", test.folder());
			programAnswer::of({"git", "init", "-q", "-b", "main", folder});
		}

		// What git prints when the test runs it.
		std::string run(const Strings& words) const {
			Strings command = {"git", "-C", folder};
			command.insert(command.end(), words.begin(), words.end());
			return text::trim(programAnswer::of(command).output);
		}

		// The words as a list, or all of them in one text.
		mcpClient::reply call(const Json& arguments) {
			return server.call("ft_git", Json::object({{"dir", folder}, {"args", arguments}}));
		}

		mcpClient::reply pipe(const Json& step) {
			return server.call("ft_pipe", Json::object({{"steps", Json::list({step.with(Json::object({{"dir", folder}}))})}}));
		}

		// A new commit's short hash.
		std::string commitAs(const std::string& author) const {
			run({"-c", "user.name=" + author, "-c", "user.email=" + author + "@example.org", "commit", "-q", "--allow-empty",
				"-m", "By " + author});
			return run({"rev-parse", "--short", "HEAD"});
		}

	private:
		std::string folder;
		mcpClient server;
	};

	void says(testCase& test, const std::string& label, const mcpClient::reply& answer, std::string_view words) {
		test.check(label, answer.says(words), answer.text);
	}

	void lacks(testCase& test, const std::string& label, const mcpClient::reply& answer, std::string_view words) {
		test.check(label, !answer.says(words), answer.text);
	}

	Strings joined(Strings words, const Strings& more) {
		words.insert(words.end(), more.begin(), more.end());
		return words;
	}

	void writeText(testCase& test, repository& git) {
		test.write("repository/a.txt", "text\n");
		git.call(Strings{"add", "a.txt"});
	}

	void refusedOptions(testCase& test) {
		repository git(test);
		writeText(test, git);
		for(const std::string& option : Strings{"--open-files-in-pag=touch ran", "-nOtouch", "--ope=touch"}) {
			says(test, "git grep " + option + " is refused", git.call(Strings{"grep", option, "text"}),
				"writes a file or runs a program");
		}
		says(test, "git grep -n is not", git.call(Strings{"grep", "-n", "text"}), "a.txt:1:text");
		lacks(test, "nor a pattern that holds an O", git.call(Strings{"grep", "-neO"}), "writes a file");
		says(test, "git diff --outpu= is refused", git.call(Strings{"diff", "--outpu=x"}), "writes a file or runs a program");
		test.same("a usage error is no signal", serverChecks::verdictOf(git.call(Strings{"status", "--nosuch"})),
			"exit 129, git's code for a usage error");
		lacks(test, "a message may start as an option does", git.call(Strings{"commit", "-m", "--output is an option"}),
			"writes a file");
	}

	void wordsAndTexts(testCase& test) {
		repository git(test);
		writeText(test, git);
		says(test, "git takes a reading command as one text", git.call("git grep -n 'text'"), "a.txt:1:text");
		says(test, "and as a pipe step", git.pipe(Json::object({{"tool", "git"}, {"args", "ls-files --stage"}})), "a.txt");
		says(test, "shell syntax in it is named", git.call(Strings{"ls-files | head -5"}), "it holds shell syntax (|)");
		says(test, "and the list of words that passes a sign as text", git.call(Strings{"ls-files | head -5"}),
			"args as a list of words");
		test.same("a commit as one text is not made, and the list to send is named",
			git.call(Strings{"commit -m 'one two'"}).text,
			"ft_git: args for commit is a list, one word an entry: [\"commit\",\"-m\",\"one two\"]");
		says(test, "nor is one that begins with git", git.call(Strings{"git", "commit", "-m", "x"}), "is a list");
		says(test, "an option before the subcommand is named", git.call(Strings{"-c", "a.b=c", "log"}),
			"git -c stands before the subcommand");
		test.write("repository/.mailmap", "Dana Kim <dana@example.org> <dk@old.example>\n");
		says(test, "git check-mailmap reads", git.call(Strings{"check-mailmap", "dk <dk@old.example>"}),
			"Dana Kim <dana@example.org>");
	}

	const std::string EXTRA_HEADER = "http.https://example.org/.extraheader";

	void configureDana(const repository& git) {
		git.run({"config", "user.name", "Dana Kim"});
		git.run({"config", EXTRA_HEADER, "AUTHORIZATION: basic c2VjcmV0"});
		git.run({"config", "remote.origin.url", "https://dana:hunter2@example.org/a.git"});
		git.run({"config", "user.email", "dana@example.org"});
	}

	void configuration(testCase& test) {
		repository git(test);
		configureDana(git);
		says(test, "git config reads one key", git.call(Strings{"config", "user.name"}), "Dana Kim");
		const mcpClient::reply listed = git.call(Strings{"config", "--local", "--list"});
		test.check("git config --list masks a credential and nothing else", listed.says("user.email=dana@example.org")
			&& listed.says("https://[masked]@example.org/a.git") && listed.says("extraheader=[masked]")
			&& !listed.says("hunter2") && !listed.says("c2VjcmV0"), listed.text);
		const mcpClient::reply secret = git.call(Strings{"config", "--get", EXTRA_HEADER});
		test.check("nor does --get print one", secret.says("[masked]") && !secret.says("c2VjcmV0"), secret.text);
		for(const Strings& options : std::vector<Strings>{Strings{"user.name", "Other"}, Strings{"--unset", "user.name"},
			Strings{"--edit"}}) {
			says(test, "git config " + options[0] + " is refused when it writes", git.call(joined({"config"}, options)),
				"runs here only to read");
		}
	}

	void oddSecrets(testCase& test) {
		repository git(test);
		configureDana(git);
		git.run({"config", "http.https://example.com/.extraheader", "AUTHORIZATION: basic\nc2Vjb25k"});
		git.run({"config", "remote.odd.url", "https://dana:p@ss@example.org/b.git"});
		for(const Strings& options : std::vector<Strings>{Strings{"--list"}, Strings{"--get-regexp", "^http"},
			Strings{"--show-origin", "--get-regexp", "extra"}}) {
			const mcpClient::reply answer = git.call(joined({"config"}, options));
			test.check("git config " + options[0] + " masks every line of a long secret",
				!answer.says("c2Vjb25k") && answer.says("extraheader"), answer.text);
		}
		says(test, "and a whole password that holds an @", git.call(Strings{"config", "--list"}),
			"remote.odd.url=https://[masked]@example.org/b.git");
	}

	void readingAndWriting(testCase& test) {
		repository git(test);
		writeText(test, git);
		configureDana(git);
		for(const Strings& words : std::vector<Strings>{Strings{"tag", "-v", "v1"},
			Strings{"branch", "--sort", "committerdate"}, Strings{"tag", "--format", "%(refname)"},
			Strings{"config", "--type", "bool", "core.bare"}, Strings{"commit", "--dry-run"},
			Strings{"commit", "--fixup=HEAD"}, Strings{"commit", "--fixup", "HEAD"}}) {
			const mcpClient::reply answer = git.call(words);
			test.check("git " + text::join(" ", words) + " is not refused", text::startsWith(answer.text, "exit "), answer.text);
		}
		for(const Strings& words : std::vector<Strings>{Strings{"tag", "--sort", "-l", "v9"},
			Strings{"tag", "--sort", "refname", "v9"}, Strings{"branch", "-v", "new"},
			Strings{"config", "--type", "bool", "core.bare", "true"}, Strings{"commit", "--fixup=amend:HEAD"},
			Strings{"commit", "--fixup", "reword:HEAD"}, Strings{"commit", "--squash=HEAD"}}) {
			const mcpClient::reply answer = git.call(words);
			test.check("git " + text::join(" ", words) + " is", text::startsWith(answer.text, "ft_git: "), answer.text);
		}
	}

	void formats(testCase& test) {
		repository git(test);
		git.commitAs("ann");
		const std::string newer = git.commitAs("bo");
		says(test, "a sign in a format given in one text is a character of it", git.call("log -1 --format=%h|%an<%s"),
			newer + "|bo<By bo");
		says(test, "one after the format is still shell syntax", git.call("log -1 --format=%h | head"),
			"it holds shell syntax (|)");
		says(test, "a format cut at its space is told what it needs", git.call("log -1 --format=%h %s"),
			"%s was a word of its own: a value with spaces needs quotes, --format=\"%h %s\", or args as a list with "
			"\"--format=%h %s\" as one entry");
		for(const std::string& reader : Strings{"show-ref --heads", "cherry main"}) {
			says(test, "git " + reader + " reads", git.call(reader), "exit 0");
		}
	}

	void logs(testCase& test) {
		repository git(test);
		const std::string older = git.commitAs("ann");
		const std::string newer = git.commitAs("bo");
		says(test, "a log of a commit and the branch that holds it says which commit it shows",
			git.call(Strings{"log", "main", "--format=%an", "-1", older}), "note: main contains " + older
				+ ", so this log starts at " + newer + " By bo, not at " + older + "; for " + older + " leave main out");
		lacks(test, "a log of that commit alone needs no note",
			git.call(Strings{"log", "--format=%an", "-1", older}), "note:");
		lacks(test, "nor does one of a range", git.call(Strings{"log", "--format=%an", older + "..main"}), "note:");
		lacks(test, "nor a whole log that shows its hashes", git.call(Strings{"log", "--oneline", "main", older}), "note:");
		const std::string odd = git.commitAs("--author");
		says(test, "the value of an option may look like an option itself",
			git.call(Strings{"log", "--format=%an", "-1", "--grep", "--author", "main", older}),
			"note: main contains " + older + ", so this log starts at " + odd);
	}

	const testGroup GROUP("server", {{"options git is refused", refusedOptions},
		{"git given words and texts", wordsAndTexts}, {"git config", configuration},
		{"odd secrets in git config", oddSecrets}, {"git reading and writing", readingAndWriting},
		{"formats of git log", formats}, {"git log of a commit and its branch", logs}});
}
