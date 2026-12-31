#include "gitRun.h"

#include "gitConfig.h"
#include "gitOptions.h"
#include "givenValue.h"
#include "orderedMap.h"
#include "regex.h"
#include "shellWords.h"
#include "toolMentions.h"

#include <algorithm>

namespace {
	const Strings SUBCOMMANDS = {"status", "diff", "log", "show", "blame", "rev-parse", "shortlog", "rev-list", "cat-file",
		"for-each-ref", "merge-base", "ls-files", "ls-tree", "describe", "name-rev", "grep", "check-mailmap",
		"show-ref", "cherry"};
	const std::string CONFIG = "config";
	// Options that put tag or branch in list form, after which a word is a pattern or a commit.
	const Strings LIST_FORM = {"-l", "--list", "--contains", "--no-contains", "--merged", "--no-merged", "--points-at"};
	// The commands that read in list form only, each with the other options it lists with; any option not here
	// (-d, -m, -f, -a for tag) is refused.
	const orderedMap<std::string, Strings> LISTERS = {
		{"tag", {"-n", "-v", "--verify", "--sort", "--format", "--column", "--no-column", "--color", "--no-color", "-i",
			"--ignore-case", "--omit-empty"}},
		{"branch", {"-a", "--all", "-r", "--remotes", "-v", "--verbose", "--sort", "--format", "--column",
			"--no-column", "--color", "--no-color", "--abbrev", "--no-abbrev", "--show-current", "-i", "--ignore-case",
			"--omit-empty"}},
	};
	// Those of them that take the next word as their value.
	const Strings VALUED = {"--sort", "--format"};
	// The options by which git tag checks the tags it is given, or lists them with their first lines.
	const Strings TAG_READS = {"-v", "--verify", "-n"};
	// Several short options in one word, whose digits are the value of the last, as in -ln3.
	const std::string CLUSTER = "~^-([A-Za-z]+)([A-Za-z]\\d*)$~";
	// Options that make a reading command write a file or run another program.
	const Strings WRITING_OPTIONS = {"--output", "--ext-diff", "--open-files-in-pager"};
	// diff's options that begin as one of these and only choose the sign before a line.
	const std::string LINE_SIGNS = "--output-indicator-";
	// The options that say how git writes a commit: a | or a < in one is a character, as no shell reads it.
	const Strings LAYOUTS = {"--format=", "--pretty="};
	// The short options of git grep that take the rest of their token as a value.
	const std::string GREP_VALUED = "efmABC";

	// Whether a long option is one that writes, --output-directory too, or a prefix of one: git takes any unique prefix
	// of an option for the option.
	bool namesWriting(const std::string& option) {
		const std::string name = option.substr(0, option.find('='));
		if(name.size() < 3 || text::startsWith(name, LINE_SIGNS)) return false;
		return std::ranges::any_of(WRITING_OPTIONS, [&](const std::string& writing) {
			return text::startsWith(writing, name) || text::startsWith(name, writing);
		});
	}

	// git grep opens a pager for an O anywhere in a cluster of short options, as in -nO. For diff and log -O names a file
	// to read, with the order of the names.
	bool opensPager(const std::string& subcommand, const std::string& option) {
		if(subcommand != "grep" || !text::startsWith(option, "-") || text::startsWith(option, "--")) return false;
		const std::size_t valued = option.find_first_of(GREP_VALUED);
		return option.find('O') < valued;
	}

	// --sort=-date is --sort; -n5 is -n.
	std::string optionName(const std::string& option) {
		if(text::startsWith(option, "-n") && text::isDigits(std::string_view(option).substr(2))) return "-n";
		return option.substr(0, option.find('='));
	}

	// The words with -avv as -a, -v and -v, so that each option is judged alone.
	Strings withoutClusters(const Strings& words) {
		Strings single;
		for(const std::string& word : words) {
			const std::optional<regex::match> cluster = regex::first(CLUSTER, word);
			if(!cluster) {
				single.push_back(word);
				continue;
			}
			for(const char letter : (*cluster)[1]) single.push_back(std::string("-") + letter);
			single.push_back("-" + (*cluster)[2]);
		}
		return single;
	}

	// Whether a name among the words is one to read, not one to create.
	bool readsNames(const std::string& subcommand, const Strings& options) {
		for(const std::string& option : options) {
			const std::string name = optionName(option);
			if(text::isOneOf(name, LIST_FORM)) return true;
			if(subcommand == "tag" && text::isOneOf(name, TAG_READS)) return true;
		}
		return false;
	}

	std::string listFormRefusal(const std::string& subcommand, const Strings& given) {
		const Strings options = withoutClusters(gitOptions::withoutValues(given, VALUED));
		const Strings& shaping = *LISTERS.find(subcommand);
		const bool isReading = readsNames(subcommand, options);
		const std::string runsOnlyToList = "; " + subcommand + " runs here only to list";
		const std::string listForm = text::join(", ", LIST_FORM);
		const std::string listOptions = listForm + ", " + text::join(", ", shaping);
		for(const std::string& option : options) {
			const std::string name = optionName(option);
			const std::string asked = "git " + subcommand + " " + option;
			const bool isOption = text::startsWith(option, "-");
			if(isOption && !text::isOneOf(name, LIST_FORM) && !text::isOneOf(name, shaping)) {
				return asked + " is not a listing option" + runsOnlyToList + " (" + listOptions + ")";
			}
			if(!isOption && !isReading) {
				return asked + " would create a " + subcommand + runsOnlyToList
					+ ": give no name, or " + listForm + " before a pattern";
			}
		}
		return "";
	}

	bool isLayout(const std::string& word) {
		return std::ranges::any_of(LAYOUTS, [&](const std::string& start) { return text::startsWith(word, start); });
	}
}

Strings gitReads::words(const Json& arguments) {
	const Strings given = givenValue::texts(arguments, "args");
	if(given.empty()) return given;
	Strings words = given;
	if(given.size() == 1) {
		const shellWords line = shellWords::of(given[0], LAYOUTS);
		if(!line.isPlain()) return given;
		words = line.words;
	}
	if(words.size() > 1 && words[0] == "git") words.erase(words.begin());
	if(words.empty() || !isReader(words[0])) return given;
	return words;
}

std::string gitReads::formProblem(const Strings& command) {
	if(command.empty()) return "";
	if(command.size() == 1) {
		const std::string problem = shellWords::of(command[0], LAYOUTS).problem();
		if(!problem.empty()) {
			return "args is one git command, run without a shell, and " + problem
				+ toolMentions::advice("; to pipe its output, the next step of an ft_pipe")
				+ "; to give git the sign as text, args as a list of words";
		}
	}
	if(!text::startsWith(command[0], "-")) return "";
	return "git " + command[0] + " stands before the subcommand, where no option is taken; args starts with "
		"the subcommand, and dir names the folder";
}

std::string gitReads::splitLayout(const Strings& command) {
	const std::size_t count = command.size();
	for(std::size_t at = 1; at < count; at++) {
		if(!isLayout(command[at - 1]) || !text::startsWith(command[at], "%")) continue;
		const std::string whole = command[at - 1] + " " + command[at];
		const std::size_t value = whole.find('=') + 1;
		return command[at] + " was a word of its own: a value with spaces needs quotes, " + whole.substr(0, value) + "\""
			+ whole.substr(value) + "\", or args as a list with " + Json(whole).plain() + " as one entry";
	}
	return "";
}

std::string gitReads::refusal(const Strings& command) {
	if(command.empty()) return "git  is not a reading command";
	const std::string& subcommand = command[0];
	const Strings options(command.begin() + 1, command.end());
	for(const std::string& option : options) {
		if(!namesWriting(option) && !opensPager(subcommand, option)) continue;
		return "git " + option + " writes a file or runs a program; text to search for goes after an = (--grep=--output)";
	}
	if(!isReader(subcommand)) return "git " + subcommand + " is not a reading command";
	if(text::isOneOf(subcommand, SUBCOMMANDS)) return "";
	if(subcommand == CONFIG) return gitConfig::refusal(options);
	return listFormRefusal(subcommand, options);
}

std::string gitReads::stepRefusal(const Json& step, const std::string& runner) {
	const Strings command = words(step);
	const std::string problem = formProblem(command);
	if(!problem.empty()) return problem;
	const std::string reason = refusal(command);
	if(reason.empty()) return "";
	return reason + "; " + runner + " runs git " + described() + ", and a commit is a call of ft_git by itself";
}

bool gitReads::isReader(const std::string& subcommand) {
	return text::isOneOf(subcommand, SUBCOMMANDS) || subcommand == CONFIG || LISTERS.has(subcommand);
}

std::string gitReads::described() {
	return text::join(", ", SUBCOMMANDS) + ", " + CONFIG + " to read, and "
		+ text::join(" and ", LISTERS.keys()) + " in list form";
}
