#include "argParser.h"
#include "callerFolder.h"
#include "commands.h"
#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "gitChange.h"
#include "gitQuery.h"
#include "pathKind.h"
#include "regex.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr std::size_t SHOWN = 30;
	constexpr char UNCHANGED = '.';
	const std::string PATHSPEC_ADVICE = "shared checkouts carry other sessions' staged files, "
		"so commit with an explicit pathspec:"
		" git commit -- <your files>";
	const std::string AHEAD_BEHIND = "~^\\+(\\d+) -(\\d+)$~";

	struct changedPath {
		std::string path;
		std::string change;
		std::string shown;
	};

	// One list by the area its data rows name, and the heading it prints under.
	struct changeList {
		std::string area;
		std::string heading;
		std::vector<changedPath> entries;
	};

	struct repositoryStatus {
		std::string commit;
		std::string head;
		std::string upstream;
		// Whether git counted the distance: it does not when the upstream branch is gone.
		bool hasDistance = false;
		long long ahead = 0;
		long long behind = 0;
		long long stashes = 0;
		changeList staged = {"staged", "staged", {}};
		changeList unstaged = {"unstaged", "unstaged", {}};
		changeList untracked = {"untracked", "untracked", {}};
		changeList conflicts = {"conflict", "conflicts", {}};

		std::vector<const changeList*> lists() const { return {&staged, &unstaged, &untracked, &conflicts}; }
	};

	class gitStatusCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	std::string rootOf(const std::string& folder) {
		if(!files::isFolder(folder)) fail("no folder " + folder);
		const std::optional<std::string> root = gitQuery::rootOf(folder);
		if(root) return *root;
		if(text::contains(files::lastProblem(), "not a git repository")) {
			fail(shownPath::of(folder) + " is not in a git repository");
		}
		fail("git does not read " + shownPath::of(folder) + ": " + files::lastProblem());
	}

	long long stashCount(const std::string& root) {
		const std::string listed = text::trim(gitQuery::in(root, {"stash", "list"}).output);
		if(listed.empty()) return 0;
		return text::countOf(listed, "\n") + 1;
	}

	// The last of the space-separated pieces of a record, a path that may hold spaces itself.
	std::string lastPiece(const std::string& record, std::size_t pieces) {
		const Strings split = text::split(" ", record, static_cast<long long>(pieces));
		if(split.size() < pieces) return "";
		return split.back();
	}

	void readHeader(repositoryStatus& status, const std::string& record) {
		const Strings pieces = text::split(" ", record, 3);
		if(pieces.size() < 3) return;
		if(pieces[1] == "branch.oid") status.commit = pieces[2];
		if(pieces[1] == "branch.head") status.head = pieces[2];
		if(pieces[1] == "branch.upstream") status.upstream = pieces[2];
		if(pieces[1] != "branch.ab") return;
		const std::optional<regex::match> counts = regex::first(AHEAD_BEHIND, pieces[2]);
		if(!counts) return;
		status.hasDistance = true;
		status.ahead = text::toInteger((*counts)[1]);
		status.behind = text::toInteger((*counts)[2]);
	}

	std::string changeWord(char letter) {
		const std::string word = gitChange::word(letter);
		if(word.empty()) return std::string(1, letter);
		return word;
	}

	// "1 XY ..." or "2 XY ...": X is the staged change, Y the unstaged one, . for none.
	void readChange(repositoryStatus& status, const std::string& record, const std::string& path,
			const std::string& from) {
		std::string shown = path;
		if(!from.empty()) shown = from + " -> " + path;
		if(record.size() < 4) return;
		const char staged = record[2];
		const char unstaged = record[3];
		if(staged != UNCHANGED) status.staged.entries.push_back({path, changeWord(staged), shown});
		if(unstaged != UNCHANGED) status.unstaged.entries.push_back({path, changeWord(unstaged), shown});
	}

	void readConflict(repositoryStatus& status, const std::string& record) {
		const std::string path = lastPiece(record, 11);
		std::string change = gitChange::conflict(text::part(record, 2, 2));
		if(change.empty()) change = "conflict";
		status.conflicts.entries.push_back({path, change, path});
	}

	// The porcelain v2 records, NUL-separated so a path needs no unquoting; a rename's original path is the
	// record after its own.
	repositoryStatus statusOf(const std::string& root) {
		const process::result read = gitQuery::in(root, {"status", "--porcelain=v2", "--branch", "-z"});
		if(read.exit != 0) fail("git status failed: " + text::trim(read.errors));
		repositoryStatus status;
		status.stashes = stashCount(root);
		const Strings records = text::split(std::string_view("\0", 1), read.output);
		const std::size_t recordCount = records.size();
		for(std::size_t index = 0; index < recordCount; index++) {
			const std::string& record = records[index];
			if(text::startsWith(record, "#")) readHeader(status, record);
			if(text::startsWith(record, "?")) {
				status.untracked.entries.push_back({text::part(record, 2), "new", text::part(record, 2)});
			}
			if(text::startsWith(record, "u")) readConflict(status, record);
			if(text::startsWith(record, "1")) readChange(status, record, lastPiece(record, 9), "");
			if(text::startsWith(record, "2") && index + 1 < recordCount) {
				index++;
				readChange(status, record, lastPiece(record, 10), records[index]);
			}
		}
		return status;
	}

	std::string distanceText(const repositoryStatus& status) {
		if(!status.hasDistance) return "its upstream " + status.upstream + " is gone";
		const std::string ahead = std::to_string(status.ahead) + " ahead";
		const std::string behind = std::to_string(status.behind) + " behind ";
		if(status.ahead > 0 && status.behind > 0) return ahead + " and " + behind + status.upstream;
		if(status.ahead > 0) return ahead + " of " + status.upstream;
		if(status.behind > 0) return behind + status.upstream;
		return "up to date with " + status.upstream;
	}

	std::string branchText(const repositoryStatus& status) {
		std::string text = "on " + status.head;
		if(status.head == "(detached)") text = "detached at " + text::part(status.commit, 0, 7);
		if(status.commit == "(initial)") return text + ", no commits yet";
		if(status.upstream.empty()) return text + ", no upstream";
		return text + ", " + distanceText(status);
	}

	std::string countsText(const repositoryStatus& status) {
		Strings parts;
		for(const changeList* list : status.lists()) {
			const std::size_t count = list->entries.size();
			if(count > 0) parts.push_back(quantity::of(count, list->area, list->heading));
		}
		if(parts.empty()) parts.push_back("clean");
		if(status.stashes > 0) parts.push_back(quantity::of(status.stashes, "stash", "stashes"));
		return text::join(", ", parts);
	}

	// "  (written 3m10s ago)": which change is the one just made; '' for a path no longer there.
	std::string writtenAgo(const std::string& path) {
		const std::optional<struct stat> status = files::linkStatus(path);
		if(!status || pathKind::isFolder(*status)) return "";
		return "  (written " + duration::ago(status->st_mtime) + ")";
	}

	// The submodules checked out below the root. gitQuery keeps git from looking for changes in their files.
	Strings submodulesIn(const std::string& root) {
		static const std::string SUBMODULE_MODE = "160000 ";
		const process::result listed = gitQuery::in(root, {"ls-files", "--stage", "-z"});
		if(listed.exit != 0) fail("git ls-files failed: " + text::trim(listed.errors));
		Strings paths;
		for(const std::string& record : text::split(std::string_view("\0", 1), listed.output)) {
			if(!text::startsWith(record, SUBMODULE_MODE)) continue;
			const std::string path = record.substr(record.find('\t') + 1);
			if(files::exists(root + "/" + path + "/.git")) paths.push_back(shownPath::onOneLine(path));
		}
		return paths;
	}

	// Shown: change and path under a heading. Data: path, area and change, tab-separated.
	void writeList(const changeList& list, const std::string& root) {
		const std::size_t count = list.entries.size();
		if(count == 0) return;
		std::string heading = list.heading + " (" + std::to_string(count) + ")";
		if(list.area == "staged") heading += " — " + PATHSPEC_ADVICE;
		ftReport::label(heading + "\n");
		for(std::size_t index = 0; index < std::min(count, SHOWN); index++) {
			const changedPath& entry = list.entries[index];
			const std::string path = root + "/" + entry.path;
			std::string shown = "  " + shownPath::onOneLine(entry.shown);
			if(list.area != "untracked") shown = "  " + text::padRight(entry.change, 13) + shown.substr(1);
			const std::string dataPath = text::replace("\t", " ", shownPath::onOneLine(entry.path));
			ftReport::row(shown + writtenAgo(path) + "\n", dataPath + "\t" + list.area + "\t" + entry.change + "\n");
			if(files::isFile(path)) ftReport::file(path);
		}
		if(count > SHOWN) ftReport::note(std::to_string(count - SHOWN) + " more " + list.heading);
	}
}

commands::Made commands::gitStatus() {
	return std::make_unique<gitStatusCommand>();
}

std::string gitStatusCommand::name() const {
	return "git_status";
}

std::string gitStatusCommand::summary() const {
	return "one summary of a git repository: branch, upstream, staged, unstaged, untracked, stashes";
}

std::string gitStatusCommand::helpText() const {
	return "usage: ft git_status [folder]\n\n"
		"Reads git status --porcelain=v2 and git stash list for the repository holding folder (default:\n"
		"the caller's base, else the current folder) and prints one sentence (branch, ahead/behind its\n"
		"upstream, counts), then the staged, unstaged, untracked and conflicted files. Staged files\n"
		"are listed apart: shared checkouts carry other sessions' staged files, so commit with an\n"
		"explicit pathspec. Changes inside submodules are not checked, and a note names those there are.\n"
		"Read-only.\n\n"
		+ argParser::optionsHelp(spec());
}

Json gitStatusCommand::spec() const {
	return Json::object({
		{"tool", "git_status"},
		{"input", nullptr},
		{"data", "path, area, change"},
		{"examples", Json::list({Json::object({{"args", Json::list({"{repo}"})}, {"needs", "gitRepo"},
			 {"expect", "result"}})})},
		{"description", "A git repository at a glance (git status -sb): branch, "
			"ahead/behind, staged, unstaged and untracked files, conflicts, stash count. Staged files are listed "
			"apart, since other sessions may stage too: commit with a pathspec."},
		{"params", Json::object({
			{"dir", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true},
				{"description", "A folder in the repository (default: base)"}})},
		})},
		{"records", true},
	});
}

int gitStatusCommand::run(const Strings& arguments) {
	const Strings given = argParser::parseSpec(spec(), arguments).positional;
	if(given.size() > 1) fail("usage: ft git_status [folder]");
	std::string folder = callerFolder::path();
	if(!given.empty()) folder = given[0];
	if(files::isFile(folder)) folder = files::folderOf(folder);
	const std::string root = rootOf(folder);
	const repositoryStatus status = statusOf(root);
	ftReport::verdict(shownPath::of(root) + ": " + branchText(status) + "; " + countsText(status));
	for(const changeList* list : status.lists()) writeList(*list, root);
	const Strings submodules = submodulesIn(root);
	if(!submodules.empty()) {
		ftReport::note("changes inside submodules are not checked: " + briefList::of(submodules)
			+ "; run git_status there");
	}
	return FT_OK;
}
