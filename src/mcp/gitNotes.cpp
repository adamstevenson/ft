#include "gitNotes.h"

#include "gitChange.h"
#include "gitOptions.h"
#include "gitQuery.h"
#include "regex.h"
#include "wording.h"

#include <algorithm>

namespace {
	bool hasAny(const Strings& options, const Strings& sought) {
		for(const std::string& option : options) {
			if(text::isOneOf(option, sought)) return true;
		}
		return false;
	}

	Strings filledLines(const std::string& output) {
		Strings lines = text::split("\n", output);
		std::erase(lines, "");
		return lines;
	}

	// git's non-empty output lines for one read in the folder a call ran in, none when it fails.
	Strings linesOf(const std::string& folder, const Strings& command) {
		const process::result read = gitQuery::in(folder, command);
		if(read.exit != 0) return {};
		return filledLines(read.output);
	}

	std::string wordOf(const std::string& folder, const Strings& command) {
		return text::join("", linesOf(folder, command));
	}

	// Whether the lines are "XY path": not porcelain v2, nor entries ended by a NUL (--null, -z alone or in a cluster).
	bool isShortStatus(const Strings& options) {
		if(hasAny(options, {"--porcelain=v2", "--porcelain=2", "--null"})) return false;
		if(!regex::kept("~^-[A-Za-z]*z[A-Za-z]*$~", options).empty()) return false;
		if(hasAny(options, {"--short", "--porcelain", "--porcelain=v1", "--porcelain=1"})) return true;
		return !regex::kept("~^-[A-Za-z]*s[A-Za-z]*$~", options).empty();
	}

	// "deleted src/legacy.js" for a line whose index column holds a change; '' for any other line, an unmerged path's
	// too, as a commit refuses it.
	std::string stagedChange(const std::string& line) {
		if(line.size() < 4 || line[2] != ' ' || !gitChange::conflict(line.substr(0, 2)).empty()) return "";
		const std::string change = gitChange::word(line[0]);
		if(change.empty()) return "";
		return change + " " + line.substr(3);
	}

	// What a plain git commit would take, read from the index column of a short status. The raw XY columns are easy to
	// misread, so the staged paths are also named in words: "staged for a plain commit (2): deleted src/legacy.js,
	// added c".
	std::string stagedWords(const Strings& options, const std::string& output) {
		if(!isShortStatus(options)) return "";
		Strings changes;
		for(const std::string& line : text::split("\n", output)) {
			const std::string change = stagedChange(line);
			if(!change.empty()) changes.push_back(change);
		}
		if(changes.empty()) return "";
		return "staged for a plain commit (" + std::to_string(changes.size()) + "): " + briefList::of(changes);
	}

	std::string headOf(const std::string& folder) {
		return wordOf(folder, {"rev-parse", "--abbrev-ref", "HEAD"});
	}

	Strings branchesOf(const std::string& folder, const std::string& mergeFilter) {
		return linesOf(folder, {"for-each-ref", mergeFilter, "HEAD", "--format=%(refname:short)", "refs/heads",
			"refs/remotes"});
	}

	std::string named(const Strings& branches) {
		if(branches.empty()) return "none";
		return text::join(", ", branches);
	}

	// The branch names of a branch listing: the current marker, worktree marker and remotes/ prefix dropped, and a
	// symbolic line (origin/HEAD -> origin/main) or detached HEAD skipped.
	Strings listedBranches(const std::string& output) {
		const std::string remotes = "remotes/";
		Strings branches;
		for(const std::string& line : text::split("\n", output)) {
			const std::string shown = text::trimLeft(text::part(line, 2), " \t");
			std::string name = shown.substr(0, shown.find_first_of(" \t"));
			if(name.empty() || name[0] == '(' || text::contains(line, " -> ")) continue;
			if(text::startsWith(name, remotes)) name.erase(0, remotes.size());
			branches.push_back(name);
		}
		return branches;
	}

	bool filtersByMerge(const Strings& options) {
		return !regex::kept("~^--(merged|no-merged|format|show-current)~", options).empty();
	}

	// "of these, merged into main (HEAD): release/2.0; not merged: feature/limiter, wip/limiter-docs"; '' for a list
	// that already filters by merge, or that names no branch but the current one. Measured: a branch list from
	// --contains was read as the unmerged branches, one of them already merged into main.
	std::string mergedWords(const Strings& options, const std::string& output, const std::string& folder) {
		if(filtersByMerge(options)) return "";
		const std::string current = headOf(folder);
		const Strings merged = branchesOf(folder, "--merged");
		Strings mergedShown;
		Strings unmergedShown;
		for(const std::string& branch : listedBranches(output)) {
			if(branch == current) continue;
			if(text::isOneOf(branch, merged)) {
				mergedShown.push_back(branch);
			} else {
				unmergedShown.push_back(branch);
			}
		}
		if(mergedShown.empty() && unmergedShown.empty()) return "";
		return "of these, merged into " + current + " (HEAD): " + named(mergedShown)
			+ "; not merged: " + named(unmergedShown);
	}

	// "--all also reads 3 commits not reachable from main (HEAD), on branches not merged into it: feature/limiter; name
	// a branch in place of --all to read only its history"; '' when --all adds nothing. Measured: shortlog --all, asked
	// for the authors of main's history, counted one who wrote only on an unmerged branch.
	std::string outsideHeadWords(const std::string& folder) {
		const long long count = text::toInteger(wordOf(folder, {"rev-list", "--count", "--all", "--not", "HEAD"}));
		if(count == 0) return "";
		std::string words = "--all also reads " + quantity::of(count, "commit", "commits")
			+ " not reachable from " + headOf(folder) + " (HEAD)";
		const Strings branches = branchesOf(folder, "--no-merged");
		if(!branches.empty()) words += ", on branches not merged into it: " + named(branches);
		return words + "; name a branch in place of --all to read only its history";
	}

	// Whether the options hold a custom format that prints none of these fields.
	bool formatLacks(const Strings& options, const std::string& fields) {
		const Strings formats = regex::kept("~^--(format=|pretty=).*%~", options);
		return !formats.empty() && !regex::matches(fields, formats[0]);
	}

	bool hidesHashes(const Strings& options) {
		return formatLacks(options, "~%[hH]~");
	}

	bool hidesCommits(const Strings& options) {
		return formatLacks(options, "~%[hHsB]~");
	}

	// log's options whose value is the next word, so that word is no revision.
	const Strings VALUED = {"-n", "--max-count", "--skip", "-S", "-G", "-L", "--grep", "--author", "--committer",
		"--since", "--after", "--until", "--before", "--date"};
	// More revisions than this are not compared, as each pair costs a git call.
	constexpr std::size_t REVISIONS_COMPARED = 5;

	// A revision as the call names it, and its commit.
	struct revision {
		std::string name;
		std::string hash;
	};

	// The single commits and branches a log names before --, none when it also names a range or leaves some out.
	std::vector<revision> plainRevisions(const Strings& options, const std::string& folder) {
		if(hasAny(options, {"--all", "--branches", "--tags", "--remotes", "--not", "--no-walk", "--stdin"})) return {};
		std::vector<revision> revisions;
		for(const std::string& word : gitOptions::withoutValues(options, VALUED)) {
			if(word == "--") break;
			if(word.empty() || word[0] == '-') continue;
			if(word[0] == '^' || text::contains(word, "..")) return {};
			const std::string hash = wordOf(folder, {"rev-parse", "--verify", "-q", word + "^{commit}"});
			if(!hash.empty()) revisions.push_back({word, hash});
		}
		if(revisions.size() > REVISIONS_COMPARED) return {};
		return revisions;
	}

	bool limitsCount(const Strings& options) {
		return !regex::kept("~^(-\\d+|-n\\d*|--max-count(=.*)?)$~", options).empty();
	}

	// The hash and subject of the first commit the same log shows.
	Strings firstShown(const Strings& options, const std::string& folder) {
		Strings command = {"log"};
		const auto paths = std::ranges::find(options, "--");
		command.insert(command.end(), options.begin(), paths);
		command.insert(command.end(), {"--no-patch", "--no-graph", "--format=%H %h %s"});
		command.insert(command.end(), paths, options.end());
		const Strings lines = linesOf(folder, command);
		if(lines.empty()) return {};
		return text::split(" ", lines[0], 2);
	}

	// "main contains 20a1bf9, so this log starts at 27b355f Trim server logging, not at 20a1bf9; for 20a1bf9 leave main
	// out". Measured: log main -1 20a1bf9 with a format of the author alone was read as the author of 20a1bf9.
	std::string containedWords(const Strings& options, const std::string& folder) {
		if(!limitsCount(options) && !hidesCommits(options)) return "";
		const std::vector<revision> revisions = plainRevisions(options, folder);
		if(revisions.size() < 2) return "";
		const Strings shown = firstShown(options, folder);
		if(shown.size() < 2) return "";
		for(const revision& inner : revisions) {
			if(inner.hash == shown[0]) continue;
			for(const revision& outer : revisions) {
				if(inner.hash == outer.hash) continue;
				if(gitQuery::in(folder, {"merge-base", "--is-ancestor", inner.hash, outer.hash}).exit != 0) continue;
				return outer.name + " contains " + inner.name + ", so this log starts at " + shown[1]
					+ ", not at " + inner.name + "; for " + inner.name + " leave " + outer.name + " out";
			}
		}
		return "";
	}

	// What a reading command's answer covers against HEAD's history.
	std::string scopeWords(const std::string& subcommand, const Strings& options, const std::string& output,
		const std::string& folder) {
		if(subcommand == "branch") return mergedWords(options, output, folder);
		const bool readsHistory = text::isOneOf(subcommand, {"log", "shortlog", "rev-list"});
		if(readsHistory && text::isOneOf("--all", options)) return outsideHeadWords(folder);
		if(subcommand == "log") return containedWords(options, folder);
		return "";
	}

	// The short hash of each word before -- that names a commit, in the order given.
	Strings namedCommits(const Strings& words, const std::string& folder) {
		Strings commits;
		for(const std::string& word : words) {
			if(word == "--") break;
			if(word.empty() || word[0] == '-') continue;
			const std::string hash = wordOf(folder, {"rev-parse", "--verify", "-q", "--short", word + "^{commit}"});
			if(!hash.empty()) commits.push_back(hash);
		}
		return commits;
	}

	// git show answers several commits in the order they were named, and a --format without %h or %H leaves the answer
	// with nothing to say which line is whose. Measured: three subjects from one show were paired with the wrong
	// commits. The note ties each named commit to its line, or gives the order when lines and commits differ.
	std::string commitWords(const Strings& options, const std::string& output, const std::string& folder) {
		if(!hidesHashes(options)) return "";
		const Strings commits = namedCommits(options, folder);
		const std::size_t count = commits.size();
		if(count < 2) return "";
		const std::string words = quantity::of(count, "commit", "commits")
			+ " named, answered in that order: ";
		const Strings lines = filledLines(output);
		if(lines.size() != count || !hasAny(options, {"-s", "--no-patch"})) {
			return words + text::join(", ", commits) + "; add %h to the format to tag each";
		}
		Strings pairs;
		for(std::size_t index = 0; index < count; index++) pairs.push_back(commits[index] + " = " + lines[index]);
		return words + text::join("; ", pairs);
	}
}

Strings gitNotes::on(const Strings& command, const std::string& output, const std::string& folder) {
	const std::string& subcommand = command[0];
	const Strings options(command.begin() + 1, command.end());
	std::string note = scopeWords(subcommand, options, output, folder);
	if(subcommand == "status") note = stagedWords(options, output);
	if(subcommand == "show") note = commitWords(options, output, folder);
	if(note.empty()) return {};
	return {note};
}
