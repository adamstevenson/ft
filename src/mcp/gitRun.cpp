#include "gitRun.h"

#include "cappedRun.h"
#include "exitStatus.h"
#include "fail.h"
#include "files.h"
#include "gitConfig.h"
#include "gitNotes.h"
#include "givenPath.h"
#include "givenValue.h"
#include "regex.h"
#include "shellWords.h"

#include <algorithm>
#include <iterator>
#include <map>

namespace {
	constexpr long long TIMEOUT = 60;
	const Strings WRITERS = {"add", "restore", "commit"};

	// git's exit code for options it does not take.
	constexpr int USAGE_ERROR = 129;

	// A checked writer's options that take a value: short ones whose value is the rest of the token or else the
	// next token, short ones that take a value only attached (-uno), and long ones whose value may be the next token.
	struct optionGrammar {
		std::string valued;
		std::string attached;
		Strings longValued;
	};

	const std::map<std::string, optionGrammar> GRAMMARS = {
		{"commit", {"mFCct", "uS", {"--message", "--file", "--reuse-message", "--reedit-message", "--template", "--author",
			"--date", "--cleanup", "--fixup", "--squash", "--trailer", "--pathspec-from-file"}}},
		{"restore", {"s", "", {"--source", "--conflict", "--pathspec-from-file"}}},
	};
	// The options that give a commit its message without an editor, or make no commit.
	const Strings MESSAGE_SOURCES = {"-m", "--message", "-F", "--file", "-C", "--reuse-message", "--no-edit", "--dry-run"};
	// --fixup takes the message from the commit it names, except in these forms, which open an editor. The words of the
	// command stand on a line each.
	const std::string FIXUP = "--fixup";
	const std::string EDITED_FIXUP = "~^--fixup[=\\n](?:amend|reword):~m";
	// --a is ambiguous to git (--all, --author), so --amend's shortest spelling is --am.
	constexpr std::size_t AMEND_LETTERS = 2;
	constexpr std::size_t WORKTREE_LETTERS = 1;

	// Adds the names of a short cluster's options, -a and -m for -am; whether the value of its last one is the next token.
	bool readCluster(const std::string& cluster, const optionGrammar& grammar, Strings& names) {
		const std::string letters = cluster.substr(1);
		for(std::size_t at = 0; at < letters.size(); at++) {
			const char letter = letters[at];
			names.push_back(std::string("-") + letter);
			if(grammar.attached.find(letter) != text::npos) return false;
			if(grammar.valued.find(letter) != text::npos) return at + 1 == letters.size();
		}
		return false;
	}

	// The options by name (--message, -m), each letter of a short cluster on its own. Values are left out, attached or in
	// the next token, so a message reading --amend is no option, and nothing after -- is read.
	Strings optionNames(const Strings& command) {
		const optionGrammar& grammar = GRAMMARS.at(command[0]);
		Strings names;
		bool isValue = false;
		for(std::size_t at = 1; at < command.size(); at++) {
			const std::string& token = command[at];
			if(isValue) {
				isValue = false;
				continue;
			}
			if(token == "--") break;
			if(text::startsWith(token, "--")) {
				names.push_back(token.substr(0, token.find('=')));
				isValue = text::isOneOf(token, grammar.longValued);
			} else if(token.size() > 1 && token[0] == '-') {
				isValue = readCluster(token, grammar, names);
			}
		}
		return names;
	}

	// Whether an option is the long one, or a prefix of it with at least this many letters after the dashes. git takes any
	// unique prefix, so one counts toward a refusal; toward an allowance only the full spelling does.
	bool abbreviates(const std::string& option, const std::string& longOption, std::size_t letters) {
		return option.size() >= 2 + letters && text::startsWith(longOption, option);
	}

	// A commit must name its message, since without one git opens an editor and the call hangs until the timeout
	// kills it, and must not amend, which rewrites history.
	std::string commitRefusal(const Strings& command) {
		const Strings options = optionNames(command);
		for(const std::string& option : options) {
			if(!abbreviates(option, "--amend", AMEND_LETTERS)) continue;
			return "git commit " + option + " amends the last commit, which rewrites history; that stays with the "
				"owner. Make a new commit instead";
		}
		for(const std::string& option : options) {
			if(text::isOneOf(option, MESSAGE_SOURCES)) return "";
		}
		if(text::isOneOf(FIXUP, options) && !regex::matches(EDITED_FIXUP, text::join("\n", command))) return "";
		return "git commit with no message opens an editor and waits until the " + std::to_string(TIMEOUT) + "-second timeout"
			" kills it; add -m \"message\" (or -F <file>, -C <commit>, --no-edit)";
	}

	// restore runs only to unstage, since restoring the worktree discards uncommitted work.
	std::string restoreRefusal(const Strings& options) {
		for(const std::string& option : options) {
			if(option != "-W" && !abbreviates(option, "--worktree", WORKTREE_LETTERS)) continue;
			return "git restore " + option + " overwrites the worktree copy, discarding uncommitted work; that stays "
				"with the owner. Only restore --staged <path>, which unstages, runs here";
		}
		if(text::isOneOf("--staged", options) || text::isOneOf("-S", options)) return "";
		return "git restore without --staged discards uncommitted work in the worktree; that stays with the owner. To "
			"unstage a path: restore --staged <path>";
	}

	std::string writerRefusal(const Strings& command) {
		if(command[0] == "commit") return commitRefusal(command);
		if(command[0] == "restore") return restoreRefusal(optionNames(command));
		return "";
	}

	// A writer whose args are one text, or begin with git: the review gate knows a commit only by a list that begins with
	// it, so the list to send is named and nothing runs.
	std::string writerFormProblem(const Strings& command) {
		Strings meant = command;
		if(command.size() == 1) meant = shellWords::of(command[0]).words;
		if(!meant.empty() && meant[0] == "git") meant.erase(meant.begin());
		if(meant.empty() || meant == command || !text::isOneOf(meant[0], WRITERS)) return "";
		return "args for " + meant[0] + " is a list, one word an entry: " + Json(meant).plain();
	}

	std::string refusal(const Strings& command) {
		for(const std::string& problem : {writerFormProblem(command), gitReads::formProblem(command)}) {
			if(!problem.empty()) return problem;
		}
		const std::string& subcommand = command[0];
		if(text::isOneOf(subcommand, WRITERS)) return writerRefusal(command);
		const std::string reason = gitReads::refusal(command);
		if(reason.empty() || gitReads::isReader(subcommand)) return reason;
		return "'" + subcommand + "' is not available here — allowed: " + text::join(", ", WRITERS)
			+ ", " + gitReads::described()
			+ ". push, pull, fetch, reset, checkout, rebase and merge are for the owner to run";
	}

	void checkCommand(const Strings& command) {
		if(command.empty()) fail("ft_git: args is required, e.g. [\"status\", \"--short\"]");
		const std::string reason = refusal(command);
		if(!reason.empty()) fail("ft_git: " + reason);
	}

	// The folder git runs in, as an absolute path. A relative dir is resolved under base, as every ft tool
	// resolves a relative path. With no dir, base is the folder, so an ft_pipe git step runs in the pipe's base.
	std::string folderIn(const Json& arguments) {
		const std::string base = givenValue::base(arguments);
		std::string given = givenValue::text(arguments, "dir");
		if(given.empty()) given = base;
		if(given.empty()) fail("ft_git: dir is required: a path inside the repository");
		if(given[0] == '/') {
			if(!files::isFolder(given)) fail("ft_git: no such directory: " + given);
			return given;
		}
		if(!text::startsWith(base, "/")) {
			fail("ft_git: dir '" + given + "' is relative and no base was given to resolve it against; pass base or an "
				"absolute dir");
		}
		const std::string folder = givenPath::under(base, given);
		if(!files::isFolder(folder)) fail("ft_git: no such directory: " + folder + " (dir '" + given + "' under base)");
		return folder;
	}

	// An editor would wait for somebody at a terminal, and commit -e opens one beside -m, so git gets one that fails.
	cappedRun::capture captured(const std::string& folder, const Strings& words) {
		Strings command = {cappedRun::onPath("ft_git", "git"), "--no-pager", "-C", folder};
		givenValue::append(command, words);
		return cappedRun::of({.tool = "ft_git", .command = command, .folder = folder, .timeout = TIMEOUT,
			.environment = {"GIT_TERMINAL_PROMPT=0", "GIT_EDITOR=false"}});
	}

	// Whether a shortlog's words name a revision, in git's own reading. The short options go unread, as rev-parse takes
	// the word after -n for its number.
	bool namesRevision(const Strings& words, const std::string& folder) {
		Strings command = {"rev-parse", "--revs-only", "--no-flags"};
		const auto paths = std::ranges::find(words, "--");
		std::copy_if(words.begin() + 1, paths, std::back_inserter(command),
			[](const std::string& word) { return !regex::matches("~^-[^-]~", word); });
		const cappedRun::capture named = captured(folder, command);
		return named.exit == 0 && !named.output.empty();
	}

	// Without a revision and a terminal git shortlog reads a log from its stdin, which is empty here, so it is given
	// the HEAD it reads in a terminal. That goes first, as a word after a path is a path.
	Strings withHead(Strings words, const std::string& folder) {
		if(words[0] == "shortlog" && !namesRevision(words, folder)) words.insert(words.begin() + 1, "HEAD");
		return words;
	}

	void maskConfig(cappedRun::capture& capture, const std::string& folder, const Strings& asked) {
		const cappedRun::capture listing = captured(folder, {"config", "-z", "--list"});
		if(listing.exit != 0) fail("ft_git: the config is not shown, as what to mask in it could not be read");
		const Strings secrets = gitConfig::longSecrets(listing.output);
		for(std::string* printed : {&capture.output, &capture.errors}) {
			*printed = gitConfig::masked(asked, *printed, secrets);
		}
	}

	std::string statusOf(const cappedRun::capture& capture) {
		if(capture.timedOut) return cappedRun::killedAfter(TIMEOUT);
		if(capture.exit == USAGE_ERROR && capture.signal == 0) {
			return "exit " + std::to_string(USAGE_ERROR) + ", git's code for a usage error";
		}
		return exitStatus::described(capture.exit);
	}
}

ftResult gitRun::run(const Json& arguments) {
	const std::string folder = folderIn(arguments);
	const Strings asked = gitReads::words(arguments);
	checkCommand(asked);
	cappedRun::capture capture = captured(folder, withHead(asked, folder));
	if(asked[0] == "config") maskConfig(capture, folder, asked);
	ftResult result = cappedRun::result(statusOf(capture), capture);
	const std::string split = gitReads::splitLayout(asked);
	if(capture.exit != 0 && !split.empty()) result.notes.push_back(split);
	// A failed or killed run may not have written all, and a list under a cut output would read as one of what is shown.
	if(capture.exit == 0 && !result.isCut) {
		givenValue::append(result.notes, gitNotes::on(asked, capture.output, folder));
	}
	return result;
}
