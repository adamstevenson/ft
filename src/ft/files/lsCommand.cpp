#include "absentPaths.h"
#include "allocatedSize.h"
#include "argParser.h"
#include "commands.h"
#include "crowdedFolders.h"
#include "descent.h"
#include "distinctFiles.h"
#include "distinctPlaces.h"
#include "doubledBackslashes.h"
#include "excludeList.h"
#include "fail.h"
#include "fileAttributes.h"
#include "files.h"
#include "folderProcesses.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "gitStatesByFolder.h"
#include "givenPath.h"
#include "lineCount.h"
#include "linkTally.h"
#include "listingNotes.h"
#include "nameGlobList.h"
#include "pathGlob.h"
#include "pathKind.h"
#include "regex.h"
#include "regexTools.h"
#include "shownPath.h"
#include "skippedFolders.h"
#include "specialFiles.h"
#include "timeBound.h"
#include "unreadableFolder.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <limits>
#include <unordered_set>

namespace {
	constexpr long long DEFAULT_LIMIT = 200;

	// A path with what lstat() and stat() say of it.
	struct foundPath {
		std::string path;
		std::optional<struct stat> own;
		std::optional<struct stat> reached;

		explicit foundPath(const std::string& path) : path(path), own(files::linkStatus(path)), reached(own) {
			if(isLink()) reached = files::status(path);
		}

		bool isLink() const { return own && pathKind::isLink(*own); }
		bool isFolder() const { return reached && pathKind::isFolder(*reached); }

		// A broken symlink has no target to ask, so it answers with the link's own time.
		long long modified() const {
			if(reached) return static_cast<long long>(reached->st_mtime);
			if(own) return static_cast<long long>(own->st_mtime);
			return 0;
		}

		bool isLaterThan(const timeBound& moment) const {
			if(reached) return moment.isBefore(*reached);
			return own && moment.isBefore(*own);
		}
	};

	// crowd: a crowded folder shown as one row. file: anything else that is no folder and no link, a socket too.
	enum class entryKind { file, folder, link, crowd };

	struct listedEntry {
		std::string path;
		entryKind kind = entryKind::file;
		// Of a link: a link is described by what it leads to, a folder's row or a file's size.
		linkChain link;
		std::string git;
		bool isFolder = false;
		// A file, or a link that leads to one: something with a size and lines to read.
		bool holdsContent = false;
		struct stat status = {};
		long long modified = 0;
		long long size = 0;
		// Nothing when they are not counted.
		std::optional<long long> lines;
		// Of a crowded folder: "400 files".
		std::string contents;
	};

	using listedEntries = std::vector<listedEntry>;

	struct listingFilter {
		bool isRecursive;
		// The levels a listing walks: 1 is the folder's own entries.
		long long depth = std::numeric_limits<long long>::max();
		nameGlobList includes;
		excludeList excludes;
		std::string regex;
		// A time every entry must be later than, when one was given.
		std::optional<timeBound> newer;
		bool countsLines;

		explicit listingFilter(const flagValues& flags) : isRecursive(flags.has("-r") || flags.has("--depth")),
			includes(nameGlobList::included(flags.text("--include"))),
				excludes(flags.text("--exclude")), countsLines(flags.has("--lines")) {
			if(flags.has("--depth")) depth = std::max(1LL, flags.integer("--depth"));
			if(flags.has("--regex")) regex = regexTools::delimit(flags.text("--regex"));
			if(flags.has("--newer")) newer = timeBound::from(flags.text("--newer"), "--newer");
		}

		// One the include globs turn away only for its letter case, while every other filter passes it, is kept for
		// the case note.
		bool passes(const foundPath& found) {
			const std::string name = files::nameOf(found.path);
			if(includes.admits(name)) return passesBesidesName(found, name);
			const Strings pieces = includes.piecesInAnyCase(name);
			if(!pieces.empty() && passesBesidesName(found, name)) includes.passOver(found.path, pieces);
			return false;
		}

	private:
		bool passesBesidesName(const foundPath& found, const std::string& name) const {
			if(!regex.empty() && !regex::matches(regex, name)) return false;
			return !newer || found.isLaterThan(*newer);
		}
	};

	entryKind kindOf(const foundPath& found) {
		if(found.isLink()) return entryKind::link;
		if(found.isFolder()) return entryKind::folder;
		return entryKind::file;
	}

	listedEntry entryFor(const foundPath& found) {
		listedEntry entry;
		entry.path = found.path;
		entry.kind = kindOf(found);
		if(found.isLink()) entry.link = linkChain::of(found.path);
		entry.isFolder = found.isFolder();
		entry.modified = found.modified();
		entry.holdsContent = found.reached && !entry.isFolder;
		if(!entry.holdsContent) return entry;
		entry.status = *found.reached;
		entry.size = static_cast<long long>(entry.status.st_size);
		return entry;
	}

	// The entries of the paths given that a filter passes.
	class listing {
	public:
		listing(const Strings& given, const flagValues& flags) : filter(flags) {
			for(const std::string& path : given) {
				const std::size_t first = entries.size();
				collect(path);
				if(entries.size() > first) markGitStates(first, givenPath::tidy(path));
			}
			if(unlisted.size() == given.size()) fail(text::join("; ", unlisted));
			keepDistinct();
			if(filter.countsLines) countLines();
		}

		listingFilter filter;
		listedEntries entries;
		// Why each path given that names nothing, or a folder that cannot be read, is not listed.
		Strings unlisted;
		// Folders a recursive walk went into, counted in the totals as the dirs it holds.
		long long walkedFolders = 0;
		// The files a glob given passed over only for their letter case.
		caseMisses globCaseMisses;

		// Only a recursive listing walks into folders it was not given, so only there can one of them crowd
		// out the rest.
		crowdedFolders crowd() const {
			std::vector<crowdedFolders::entry> sizes;
			if(filter.isRecursive) {
				for(const listedEntry& entry : entries) {
					sizes.push_back({entry.path, entry.size, entry.modified, entry.kind == entryKind::file});
				}
			}
			return crowdedFolders(sizes, listedFolders);
		}

		// A recursive listing lists a link to a folder but never walks it, which could loop or leave the tree.
		void linkedFoldersNote() const {
			if(linkedFolders.empty()) return;
			ftReport::note("did not walk " + quantity::of(linkedFolders.size(), "linked folder", "linked folders")
				+ ": " + briefList::ofPaths(linkedFolders) + "; list it by name to see inside");
		}

		// "; NOT listed: no such file or directory: old.log", '' when every path given is.
		std::string unlistedWords() const {
			if(unlisted.empty()) return "";
			return "; NOT listed: " + text::join("; ", unlisted);
		}

		// "could not read logs/old/ (mode 0311), cache/ (mode 0000)", '' when every folder was read.
		std::string unreadableWords() const {
			if(unreadableFolders.empty()) return "";
			return "could not read " + unreadableFolder::listed(unreadableFolders);
		}

	private:
		using openFolders = descent<std::string, std::string>;

		// The folders the listing walked from: those the call named, and those its globs matched.
		Strings listedFolders;
		Strings linkedFolders;
		// Folders inside a recursive listing that could not be read.
		Strings unreadableFolders;
		gitStatesByFolder gitKnown;

		void add(const foundPath& found) {
			if(found.own) entries.push_back(entryFor(found));
		}

		// One path's entries: a directory's contents, the file itself, or a glob's matches.
		void collect(const std::string& given) {
			const std::string path = givenPath::tidy(given);
			const foundPath found(path);
			if(found.isFolder()) {
				if(files::isReadable(path)) {
					collectListedFolder(path);
				} else {
					unlisted.push_back("cannot read directory: " + unreadableFolder::listed({path}));
				}
				return;
			}
			if(found.own) {
				add(found);
				return;
			}
			if(!pathGlob::isPattern(path)) {
				unlisted.push_back(absentPaths::words({path}, "no such file or directory"));
				return;
			}
			Strings matches;
			const std::optional<ftError> unmatched = failureOf([&]() {
				matches = pathGlob::expandNoting(given, globCaseMisses);
			});
			if(unmatched) unlisted.push_back(unmatched->message);
			for(const std::string& match : matches) {
				if(filter.excludes.excludesFound(match, path)) continue;
				const foundPath matched(match);
				if(matched.isFolder() && filter.isRecursive) {
					collectListedFolder(match);
				} else if(filter.passes(matched)) {
					add(matched);
				}
			}
		}

		// A folder named by the call, which a path given to exclude is also read relative to: its entries, or with
		// recursive every file beneath it down to the depth asked for.
		void collectListedFolder(const std::string& folder) {
			listedFolders.push_back(folder);
			filter.excludes.searchFrom(folder);
			openFolders way;
			enter(folder, way);
			while(way.next()) {
				const std::string path = text::trimRight(way.folder(), "/") + "/" + way.entry();
				if(filter.excludes.excludes(path)) continue;
				const foundPath found(path);
				if(!isWalkedInto(found, way.depth())) {
					collectEntry(found);
				} else if(!text::isOneOf(way.entry(), skippedFolders::STATE)) {
					// ft grep -r skips the folders of that list too.
					walkedFolders++;
					enter(path, way);
				}
			}
		}

		void enter(const std::string& folder, openFolders& way) {
			std::optional<Strings> names = files::names(folder);
			if(names && unreadableFolder::canEnter(folder)) {
				way.enter(folder, std::move(*names));
			} else {
				unreadableFolders.push_back(folder);
			}
		}

		// The depth is that of the folder the entry is in.
		bool isWalkedInto(const foundPath& found, long long depth) const {
			return filter.isRecursive && depth < filter.depth && found.isFolder() && !found.isLink();
		}

		// An include glob names files, so a filtered listing shows no folders.
		void collectEntry(const foundPath& found) {
			const bool isLinkedFolder = found.isLink() && found.isFolder();
			const bool isListed = !found.isFolder() || isLinkedFolder || filter.includes.isEmpty();
			if(isListed && filter.passes(found)) add(found);
			if(filter.isRecursive && isLinkedFolder) linkedFolders.push_back(found.path);
		}

		// What git sees of each entry collected from one path, from the `git status` of that path's folder:
		// "modified", "untracked", "ignored"; for a tracked folder, "3 changed inside"; '' when clean.
		void markGitStates(std::size_t first, const std::string& path) {
			std::string folder = path;
			if(!files::isFolder(path)) folder = files::folderOf(path);
			const gitStates& git = gitKnown.of(folder);
			if(!git.knows()) return;
			const std::size_t total = entries.size();
			for(std::size_t index = first; index < total; index++) {
				listedEntry& entry = entries[index];
				entry.git = git.of(entry.path);
				if(!entry.git.empty() || entry.kind != entryKind::folder) continue;
				const long long changed = git.changedInside(entry.path);
				if(changed > 0) entry.git = std::to_string(changed) + " changed inside";
			}
		}

		// Paths that overlap (a folder and a file in it, d and d/, a path and a link to its folder) list each
		// entry once: entries are the same when their real folder and own name are. A link and its target
		// stay two entries.
		void keepDistinct() {
			distinctPlaces places;
			std::erase_if(entries, [&](const listedEntry& entry) { return !places.add(entry.path); });
		}

		void countLines() {
			for(listedEntry& entry : entries) {
				// Reading a pipe would wait for a writer.
				if(entry.holdsContent && pathKind::isFile(entry.status)) entry.lines = lineCount::of(entry.path);
			}
		}
	};

	void sortEntries(listedEntries& entries, const std::string& order) {
		if(order == "name") {
			std::stable_sort(entries.begin(), entries.end(),
				[](const listedEntry& left, const listedEntry& right) { return left.path < right.path; });
		} else if(order == "time") {
			std::stable_sort(entries.begin(), entries.end(),
				[](const listedEntry& left, const listedEntry& right) { return left.modified > right.modified; });
		} else if(order == "size") {
			std::stable_sort(entries.begin(), entries.end(),
				[](const listedEntry& left, const listedEntry& right) { return left.size > right.size; });
		} else {
			fail("--sort takes name, time or size, not " + order);
		}
	}

	// The rows to print: each entry, but a crowded folder's entries as one row where the first of them sorts.
	listedEntries foldedRows(const listedEntries& entries, const crowdedFolders& crowd) {
		listedEntries rows;
		std::unordered_set<std::string> folded;
		for(const listedEntry& entry : entries) {
			const std::string folder = crowd.holding(entry.path);
			if(folder.empty()) {
				rows.push_back(entry);
				continue;
			}
			if(!folded.insert(folder).second) continue;
			const crowdedFolders::folderTally tally = crowd.tally(folder);
			listedEntry row;
			row.path = folder;
			row.kind = entryKind::crowd;
			row.isFolder = true;
			row.modified = tally.newest;
			row.size = tally.bytes;
			row.contents = tally.counted();
			rows.push_back(row);
		}
		return rows;
	}

	// " with include *.php, newer 1d": the filters an empty listing passed through, '' for none.
	std::string filterWords(const flagValues& flags) {
		Strings filters;
		for(const char* word : {"include", "exclude", "regex", "depth", "newer"}) {
			const std::string flag = std::string("--") + word;
			if(flags.has(flag)) filters.push_back(std::string(word) + " " + flags.text(flag));
		}
		if(filters.empty()) return "";
		return " with " + text::join(", ", filters);
	}

	std::string minuteOf(long long time) {
		return wallClock::format("Y-m-d H:i", time);
	}

	// A folder ends in /; a link to one does not, since it is listed as the link it is.
	std::string nameEnding(const listedEntry& entry) {
		if(entry.kind == entryKind::folder || entry.kind == entryKind::crowd) return "/";
		return "";
	}

	std::string sizeColumn(const listedEntry& entry) {
		if(entry.holdsContent || entry.kind == entryKind::crowd) return std::to_string(entry.size);
		return "-";
	}

	// '' when the listing counts no lines; '-' in a counting listing for a row with no count, so columns align.
	// A crowded folder's row has the count of its entries here.
	std::string linesColumn(const listedEntry& entry, bool countsLines) {
		if(entry.kind == entryKind::crowd) return entry.contents;
		if(!countsLines) return "";
		if(!entry.lines) return "-";
		return quantity::of(*entry.lines, "line", "lines");
	}

	// "    2048  2026-11-19 12:03  a.php": the exact bytes and modified time, the line count when lines are counted, the
	// attributes when asked for, then the name, a link's target after it, and what git sees of it.
	std::string rowText(const listedEntry& entry, bool countsLines, bool isDetailed) {
		std::string row = text::padLeft(sizeColumn(entry), 8) + "  " + minuteOf(entry.modified);
		const std::string lines = linesColumn(entry, countsLines);
		if(!lines.empty()) row += "  " + text::padRight(lines, 11);
		if(isDetailed) row += "  " + fileAttributes::columns(entry.path);
		row += "  " + shownPath::of(entry.path) + nameEnding(entry);
		if(entry.kind == entryKind::link) row += entry.link.arrow();
		if(entry.holdsContent) row += allocatedSize::sparseMark(entry.status);
		if(!entry.git.empty()) row += "  [" + entry.git + "]";
		return row + "\n";
	}

	// What a pipe step reads of an entry: path, bytes and ISO modified time, tab-separated; a link's path
	// carries its target as "path -> target". A folder's size is -, as is a broken link's, so a sum of
	// sizes passes them over.
	std::string dataRow(const listedEntry& entry) {
		std::string path = shownPath::whole(entry.path) + nameEnding(entry);
		if(entry.kind == entryKind::link) path += " -> " + entry.link.firstTarget();
		return path + "\t" + sizeColumn(entry) + "\t" + wallClock::format("c", entry.modified) + "\n";
	}

	std::string lineTotal(const listedEntries& entries) {
		long long lines = 0;
		for(const listedEntry& entry : entries) {
			if(entry.kind != entryKind::link) lines += entry.lines.value_or(0);
		}
		return quantity::of(lines, "line", "lines");
	}

	// "5 regular files, 2 symlinks (1 broken) not counted as files, 3 dirs, 103424 bytes, 1902 lines; newest
	// logs/worker-1.log (2026-11-19 12:03)":
	// the dirs listed and those a recursive walk went through, the lines only when counted.
	// Links are counted apart, their targets' bytes left out, so a file and a link to it count once; a
	// file with several names (hard links) is one file too: "2 regular files (3 names: 1 file has 2 names)".
	// The newest file is named whatever order the rows are in, since "which changed last" is the
	// question a listing is most often for and `ls -lt` answers it by sorting.
	std::string totals(const listing& listing) {
		long long files = 0;
		distinctFiles distinct;
		specialFiles specials;
		linkTally links;
		long long folders = listing.walkedFolders;
		const listedEntry* newest = nullptr;
		for(const listedEntry& entry : listing.entries) {
			if(entry.kind == entryKind::link) {
				links.add(entry.link);
				continue;
			}
			if(entry.isFolder) {
				folders++;
				continue;
			}
			files++;
			if(entry.holdsContent && !pathKind::isFile(entry.status)) {
				specials.add(entry.status);
			} else {
				distinct.add(entry.status);
			}
			if(newest == nullptr || entry.modified > newest->modified) newest = &entry;
		}
		Strings counts = {quantity::of(files, "file", "files")};
		if(distinct.sharesNames() || links.count() > 0 || !specials.isEmpty()) {
			counts = {distinct.regularLabel() + specials.clause()};
		}
		if(links.count() > 0) counts.push_back(links.label());
		if(folders > 0) counts.push_back(quantity::of(folders, "dir", "dirs"));
		counts.push_back(byteSize::exact(distinct.bytes()));
		if(listing.filter.countsLines) counts.push_back(lineTotal(listing.entries));
		const std::string counted = text::join(", ", counts);
		if(files < 2) return counted;
		return counted + "; newest " + shownPath::of(newest->path) + " (" + minuteOf(newest->modified) + ")";
	}

	// The notes on the files the listing holds: their names, sizes, ages and line endings.
	void writeFileNotes(const listedEntries& entries) {
		Strings paths;
		sizeAgeChoice choice;
		for(const listedEntry& entry : entries) {
			if(!entry.holdsContent) continue;
			paths.push_back(entry.path);
			if(entry.kind != entryKind::link) choice.add(entry.status);
		}
		ftReport::note(nameLookAlikes::note(paths));
		ftReport::note(choice.listingNote());
		ftReport::note(lineEndingMix::note(paths));
	}

	void printRows(const listedEntries& rows, const flagValues& flags, bool countsLines) {
		long long limit = DEFAULT_LIMIT;
		if(flags.has("--limit")) limit = std::max(1LL, flags.integer("--limit"));
		const long long total = static_cast<long long>(rows.size());
		const long long shown = std::min(limit, total);
		const bool isDetailed = flags.has("--detail");
		const wallClock::keptZone untilPrinted;
		for(long long index = 0; index < shown; index++) {
			const listedEntry& entry = rows[static_cast<std::size_t>(index)];
			ftReport::row(rowText(entry, countsLines, isDetailed), dataRow(entry));
			if(entry.holdsContent) {
				ftReport::file(entry.path);
			} else if(entry.isFolder) {
				ftReport::folder(entry.path);
			}
		}
		if(total > limit) {
			ftReport::note(std::to_string(total - limit) + " more; limit=" + std::to_string(total) + " shows them all");
		}
	}

	int answer(const Strings& given, const flagValues& flags) {
		listing found(given, flags);
		sortEntries(found.entries, flags.text("--sort", "name"));
		const std::string unmatched = found.filter.excludes.unmatchedWords();
		const nameGlobList& includes = found.filter.includes;
		const std::string globSelector = pathGlob::caseSelector(found.globCaseMisses);
		if(found.entries.empty()) {
			std::string unread = found.unreadableWords();
			if(!unread.empty()) unread = "; " + unread;
			return ftReport::noResult("nothing to list in " + text::join(" ", given) + filterWords(flags) + unmatched
				+ found.unlistedWords() + unread
				+ includes.caseMisses().clause(includes.foldedSelector()) + found.globCaseMisses.clause(globSelector));
		}
		ftReport::verdict(totals(found) + unmatched + found.unlistedWords());
		includes.caseMisses().writeNote(includes.foldedSelector());
		found.globCaseMisses.writeNote(globSelector);
		const crowdedFolders crowd = found.crowd();
		printRows(foldedRows(found.entries, crowd), flags, found.filter.countsLines);
		crowd.writeNote();
		found.linkedFoldersNote();
		const std::string unread = found.unreadableWords();
		if(!unread.empty()) ftReport::note(unread + "; the listing holds only what could be read");
		ftReport::note(folderProcesses::note(given));
		writeFileNotes(found.entries);
		return FT_OK;
	}

	class lsCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::ls() {
	return std::make_unique<lsCommand>();
}

std::string lsCommand::name() const {
	return "ls";
}

std::string lsCommand::summary() const {
	return "list files and directories with size and modified time";
}

std::string lsCommand::helpText() const {
	return "usage: ft ls [-r] [--depth <n>] [--lines] [--detail] [--include <glob>] "
		"[--exclude <glob>] [--regex <pcre>] [--newer <when>]\n"
		"             [--sort name|time|size] [--limit <n>] <path...>\n\n"
		"Lists each path: a directory's entries (every file under it with -r), a glob's\n"
		"matches, or the file itself. A first line totals them; each line under it is size,\n"
		"modified time and path, with --lines the line count before the path. A symlink shows\n"
		"where it points, marked (broken) or (loop) when it leads nowhere, and is counted apart;\n"
		"-r never walks a linked folder.\n"
		"Inside a git repository an entry git sees as changed, staged, untracked or ignored is\n"
		"marked [modified], [staged], [untracked] or [ignored], from one git status per folder.\n"
		"--detail adds permissions, owner and whether you can write it. Hidden files are always listed, and\n"
		"a path that cannot be listed is named beside the others.\n\n"
		"In place of the shell: --sort time is ls -t, -r --include '*.php' is find -name '*.php', --depth 2 is\n"
		"find -maxdepth 2, --newer 1d is find -mtime -1 (a file's name works too), --lines a b is wc -l a b, and\n"
		"--detail is ls -l.\n\n"
		+ argParser::optionsHelp(spec());
}

Json lsCommand::spec() const {
	return Json::object({
		{"tool", "ls"},
		{"input", "paths"},
		{"coveredParams", Json::object({{"all", sharedParams::alwaysOn(
			"dropped all=true: ft_ls always lists hidden files")}})},
		{"data", "path (a link: path -> target), bytes, mtime ISO"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"--limit", "3", "{dir}"})}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"--include", "*.none", "{dir}"})}, {"expect", "noResult"}}),
		})},
		{"description", "List folders and files (ls, find -name, wc -l): totals, then each entry's size and modified time. "
			"sort=\"time\" (ls -t) or \"size\"; recursive=true with include=\"*.php\" walks like find; "
			"lines=true counts lines. Links show -> target; git marks [modified], [untracked], [ignored]."},
		{"params", Json::object({
			{"paths", sharedParams::param("paths", Json::object({{"cli", "positional"}, {"path", true}, {"required", true}}))},
			{"recursive", Json::object({{"type", "boolean"}, {"cli", "-r"}, {"aliases", Json::list({"--recursive"})},
				{"description", "Every file below (skips .git, linked folders)"}})},
			{"lines", Json::object({{"type", "boolean"}, {"cli", "--lines"}, {"terse", true},
				{"description", "Add line counts"}})},
			{"detail", Json::object({{"type", "boolean"}, {"cli", "--detail"}, {"aliases", Json::list({"-l"})},
				{"description", "Add mode, owner:group, writable or not"}})},
			{"include", Json::object({{"type", "string"}, {"cli", "--include"}, {"placeholder", "glob"},
				{"description", "Only names matching globs (a,b)"}})},
			{"exclude", sharedParams::param("exclude", Json::object({{"cli", "--exclude"}, {"placeholder", "glob"}}))},
			{"regex", Json::object({{"type", "string"}, {"cli", "--regex"}, {"placeholder", "pcre"}, {"bare", true},
				{"terse", true},
				{"description", "Only names matching this PCRE"}})},
			{"depth", Json::object({{"type", "integer"}, {"cli", "--depth"}, {"placeholder", "n"},
				{"description", "Levels walked (1: the folder only)"}})},
			{"newer", Json::object({{"type", "string"}, {"cli", "--newer"}, {"placeholder", "when"}, {"bare", true},
				{"description", "Modified after a date, an age (30m, 2h, 3d) or a file's time"}})},
			{"sort", Json::object({{"type", "string"}, {"cli", "--sort"}, {"placeholder", "order"}, {"bare", true},
				{"description", "name, time (newest first) or size (largest first)"}})},
			{"limit", Json::object({{"type", "integer"}, {"cli", "--limit"}, {"placeholder", "n"},
				{"description", "Most rows (default " + std::to_string(DEFAULT_LIMIT) + "); totals count all"}})},
		})},
		{"records", true},
	});
}

int lsCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const Strings& given = parsed.positional;
	if(given.empty()) fail("usage: ft ls [flags] <path...>");
	return doubledBackslashes::answered([&given](const flagValues& flags) { return answer(given, flags); },
		parsed.flags, "");
}
