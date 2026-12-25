#include "allocatedSize.h"
#include "commands.h"
#include "crowdedFolders.h"
#include "distinctFiles.h"
#include "distinctPlaces.h"
#include "doubledBackslashes.h"
#include "fail.h"
#include "files.h"
#include "fileSelection.h"
#include "fileTree.h"
#include "folderProcesses.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "givenFiles.h"
#include "linkChain.h"
#include "linkTally.h"
#include "listingNotes.h"
#include "pathGlob.h"
#include "shownPath.h"
#include "skippedFolders.h"
#include "specialFiles.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <unordered_set>

namespace {
	constexpr long long DEFAULT_LIMIT = 100;
	constexpr std::size_t EXTENSIONS_SHOWN = 8;
	constexpr std::size_t PASSED_OVER_SHOWN = 5;
	const std::string UNSEEN_HINT = "all=true searches them";

	// The names of the file ft find --samefile asks about, counted as the search meets them. The kernel keeps how
	// many names a file has but not where, so one outside the folders searched shows only in that count.
	class sameFileNames {
	public:
		// '' when no file was asked about.
		explicit sameFileNames(const std::string& path) {
			if(path.empty()) return;
			const struct stat status = walkedEntry(path).status();
			// A folder's link count is not of names.
			if(S_ISDIR(status.st_mode)) return;
			isAsked = true;
			device = status.st_dev;
			inode = status.st_ino;
			total = static_cast<long long>(status.st_nlink);
		}

		void add(const walkedEntry& entry) {
			if(!isAsked || entry.status().st_ino != inode || entry.status().st_dev != device) return;
			const std::string folder = files::resolved(files::folderOf(entry.path())).value_or("");
			found.insert(folder + "/" + files::nameOf(entry.path()));
		}

		// "; 2 of the file's 3 names are in the folders searched, the other 1 outside them ..." after a verdict.
		std::string words() const {
			if(!isAsked) return "";
			const long long met = static_cast<long long>(found.size());
			const std::string all = std::to_string(total);
			if(met == 0) {
				return "; none of the file's names (" + all
					+ ") is in the folders searched, unless in one skipped or unreadable";
			}
			if(met < total) {
				return "; " + std::to_string(met) + " of the file's " + quantity::of(total, "name", "names")
					+ " are in the folders searched, the other "
					+ std::to_string(total - met) + " outside them or in one skipped or unreadable";
			}
			if(total == 1) return "; the file has no other name";
			return "; all " + all + " names of the file are in the folders searched";
		}

	private:
		bool isAsked = false;
		dev_t device = 0;
		ino_t inode = 0;
		long long total = 0;
		std::unordered_set<std::string> found;
	};

	// What a search found: each match's path, bytes (0 for a folder or link) and modified time, with its kind,
	// and the counts of the summary line.
	class findMatches {
	public:
		void add(const walkedEntry& entry);
		bool isEmpty() const { return entries.empty(); }
		// "42 files, 2 folders, 1 link (1 broken), 3250585 bytes (3.1MB); by extension: .php 30 (2097152 bytes, 2MB),
		// .js 8 (1048576 bytes, 1MB)"; every match is counted, the ones past the limit too. A file with several names
		// (hard links) among the matches is one file: its bytes count once, and the count says
		// "24 regular files (25 names: 1 file has 2 names)". Pipes, sockets and devices are counted apart.
		std::string summaryLine() const;
		Strings regularFiles() const;
		const sizeAgeChoice& choice() const { return sizesAndAges; }
		// A row for each match, a crowded folder's matches being one row in place of the folder's own or else where its
		// first match sorts.
		void printRows(const crowdedFolders& crowd, std::size_t limit) const;
		const std::vector<crowdedFolders::entry>& listed() const { return entries; }

	private:
		struct extensionTally {
			long long count = 0;
			long long bytes = 0;
		};

		std::vector<crowdedFolders::entry> entries;
		// The mode of each entry.
		std::vector<mode_t> modes;
		long long folders = 0;
		linkTally links;
		distinctFiles files;
		specialFiles specials;
		orderedMap<std::string, extensionTally> extensions;
		sizeAgeChoice sizesAndAges;

		std::string extensionText() const;
		void printRow(std::size_t index) const;
	};

	class findCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	std::string rowStart(const std::string& size, long long modified) {
		return text::format("%8s  ", size.c_str()) + wallClock::format("Y-m-d H:i", modified) + "  ";
	}

	// "   48128  2026-12-09 12:12  data/thumbs/ (400 files)": the bytes and newest time of what it holds.
	void printCrowdRow(const std::string& folder, const crowdedFolders::folderTally& tally) {
		const std::string bytes = std::to_string(tally.bytes);
		ftReport::row(rowStart(bytes, tally.newest) + shownPath::of(folder) + "/ (" + tally.counted() + ")\n",
			folder + "/\t" + bytes + "\n");
	}

	std::string nothingSentence(const Strings& roots, const fileSelection& selection, long long searched) {
		Strings shown;
		for(const std::string& root : roots) shown.push_back(shownPath::marked(root));
		std::string readable;
		if(!selection.walk().unreadable().empty()) readable = "that could be read ";
		return "nothing " + readable + "under " + briefList::of(shown) + " matches " + selection.described()
			+ " (searched " + quantity::readable(searched, "entry", "entries") + ")";
	}

	// The files passed over that end as the matches do, under the rows of the matches: runs read the rows, twice, and
	// not the verdict that named inbox/invoice 2026-01-22.csv. No data rows, so a pipe takes the matches alone.
	void printPassedOver(const Strings& paths) {
		if(paths.empty()) return;
		ftReport::label("passed over by the name rule, though ending the same way:\n");
		const std::size_t shown = std::min(paths.size(), PASSED_OVER_SHOWN);
		for(std::size_t index = 0; index < shown; index++) {
			const walkedEntry entry(paths[index]);
			const struct stat& status = entry.status();
			ftReport::label(rowStart(std::to_string(status.st_size), static_cast<long long>(status.st_mtime))
				+ shownPath::of(paths[index]) + "\n");
		}
		if(paths.size() > shown) ftReport::label(std::to_string(paths.size() - shown) + " more\n");
	}

	// The answer for these flags over the paths given; run() asks again with a doubled regex read as one.
	int answer(const Strings& given, const flagValues& flags) {
		fileSelection selection(findCriteria(flags), flags, skippedFolders::BULKY);
		caseMisses globCaseMisses;
		const Strings roots = givenFiles::existing(given, globCaseMisses, selection.excludes());
		treeWalk& walk = selection.walk();
		if(flags.has("--depth")) walk.limitDepth(std::max(1LL, flags.integer("--depth")));
		sameFileNames names(flags.text("--samefile"));
		findMatches matches;
		// Files only the name rule turned away, for the words on names ending as the matches do.
		Strings passedOver;
		long long searched = 0;
		distinctPlaces places;
		const bool canRepeat = distinctPlaces::overlap(roots);
		const auto consider = [&](const walkedEntry& entry) {
			if(canRepeat && !places.add(entry.path())) return;
			searched++;
			names.add(entry);
			if(selection.accepts(entry)) {
				matches.add(entry);
			} else if(entry.isFile() && selection.nameRuleTurnsAway(entry)) {
				passedOver.push_back(entry.path());
			}
		};
		for(const std::string& root : roots) {
			if(fileTree::isFolder(root)) {
				walk.entries(root, consider);
			} else {
				consider(walkedEntry(root));
			}
		}
		if(matches.isEmpty()) {
			Strings lookedUnder = roots;
			if(roots.empty()) lookedUnder = given;
			return ftReport::noResult(nothingSentence(lookedUnder, selection, searched) + names.words()
				+ selection.unmatchedWords() + selection.pathRegexClause() + walk.unseenWords(UNSEEN_HINT)
				+ selection.caseClause() + selection.regexCaseWords());
		}
		const Strings matchedFiles = matches.regularFiles();
		const nameLookAlikes::sameEnding alike = nameLookAlikes::endingAlike(matchedFiles, passedOver);
		ftReport::verdict(matches.summaryLine() + names.words() + selection.unmatchedWords()
			+ selection.regexCaseWords() + alike.words());
		selection.writeCaseNote();
		globCaseMisses.writeNote(pathGlob::caseSelector(globCaseMisses));
		const crowdedFolders crowd(matches.listed(), roots);
		matches.printRows(crowd, static_cast<std::size_t>(std::max(1LL, flags.integer("--limit", DEFAULT_LIMIT))));
		printPassedOver(alike.paths);
		crowd.writeNote();
		walk.notes(UNSEEN_HINT);
		// Advice on size and age, last in the answer, drew the eye from a file the verdict says was passed over.
		if(alike.paths.empty()) ftReport::note(matches.choice().note(flags));
		ftReport::note(folderProcesses::note(roots));
		ftReport::note(nameLookAlikes::note(matchedFiles));
		ftReport::note(lineEndingMix::note(matchedFiles));
		return FT_OK;
	}
}

commands::Made commands::find() {
	return std::make_unique<findCommand>();
}

std::string findCommand::name() const {
	return "find";
}

std::string findCommand::summary() const {
	return "files by name, type, size and age, under a summary by extension and total size";
}

std::string findCommand::helpText() const {
	return "usage: ft find [--name <glob>] [--iname <glob>] [--regex <pcre>] [--type f|d|l] [--size +N|-N|N] "
		"[--newer <when>]\n"
		"               [--older <when>] [--samefile <path>] [--exclude <glob>] [--depth <n>] [--all] [--limit <n>] "
		"<path...>\n\n"
		"Lists the paths under each folder that match every criterion given, with size and modified\n"
		"time, under a summary: counts, total size and a breakdown by extension. Skips .git,\n"
		"node_modules and vendor unless --all, and says when it did. A symlink is never followed:\n"
		"it is listed with its target, marked (broken) or (loop), --name tests its own name and\n"
		"--size tests regular files only and takes find's form too (+4095c, 4096c exactly). Sizes are exact bytes.\n"
		"--samefile lists a file's hard links and says whether any lies outside the folders searched.\n"
		"--name and --iname given together must both match, as with find; the answer says so.\n"
		"ft hash and ft du take the same name, iname, size, type, exclude and all.\n\n"
		+ argParser::optionsHelp(spec());
}

Json findCommand::spec() const {
	const Json paths = Json::object({
		{"paths", sharedParams::param("paths",
			Json::object({{"cli", "positional"}, {"path", true}, {"required", true}}))},
	});
	const Json own = Json::object({
		{"regex", Json::object({{"type", "string"}, {"cli", "--regex"}, {"placeholder", "pcre"}, {"bare", true},
			{"terse", true},
			{"description", "Name PCRE"}})},
		{"depth", Json::object({{"type", "integer"}, {"cli", "--depth"}, {"placeholder", "n"}, {"bare", true},
			{"description", "Max depth"}})},
		{"newer", Json::object({{"type", "string"}, {"cli", "--newer"}, {"placeholder", "when"}, {"bare", true},
			{"description", "Since (2h, date)"}})},
		{"older", Json::object({{"type", "string"}, {"cli", "--older"}, {"placeholder", "when"}, {"bare", true},
			{"description", "Before"}})},
		{"samefile", Json::object({{"type", "string"}, {"cli", "--samefile"}, {"placeholder", "path"}, {"path", true},
			{"description", "Its hard links"}})},
		{"limit", Json::object({{"type", "integer"}, {"cli", "--limit"}, {"placeholder", "n"},
			{"description", "Shown (" + std::to_string(DEFAULT_LIMIT) + ")"}})},
	});
	return Json::object({
		{"tool", "find"},
		{"input", "paths"},
		{"synonyms", Json::object({{"path", "paths"}})},
		{"coveredParams", Json::object({{"recursive", sharedParams::alwaysOn(
			"dropped recursive=true: ft_find always searches every folder below; depth=N limits it")}})},
		{"data", "path (a link: path -> target), bytes (- for a folder or link)"},
		{"examples", Json::list({
			Json::object({{"args", Strings{"--name", "*.txt", "{dir}"}}, {"expect", "result"}}),
			Json::object({{"args", Strings{"--name", "*.none", "{dir}"}}, {"expect", "noResult"}}),
		})},
		{"description", "`find d -name \"*.log\" -size +10M -mtime -1` = paths=[\"d\"] name=*.log size=+10M newer=1d."
			" Skips .git, node_modules, vendor."},
		{"params", paths.with(fileSelection::params("Skip nothing")).with(own)},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int findCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	if(parsed.positional.empty()) fail("usage: ft find [flags] <path...>");
	return doubledBackslashes::answered([&](const flagValues& flags) { return answer(parsed.positional, flags); },
		parsed.flags, "");
}

void findMatches::add(const walkedEntry& entry) {
	const struct stat& status = entry.status();
	long long bytes = 0;
	if(entry.isFile()) bytes = static_cast<long long>(status.st_size);
	const bool isFile = !entry.isFolder() && !entry.isLink();
	entries.push_back({entry.path(), bytes, static_cast<long long>(status.st_mtime), isFile});
	modes.push_back(status.st_mode);
	sizesAndAges.add(status);
	if(entry.isFolder()) {
		folders++;
	} else if(entry.isLink()) {
		links.add(linkChain::of(entry.path()));
	} else if(!entry.isFile()) {
		specials.add(status);
	} else {
		files.add(status);
		std::string extension = text::lower(files::extensionOf(entry.path()));
		if(extension.empty()) {
			extension = "(none)";
		} else {
			extension = "." + extension;
		}
		extensionTally& tally = extensions[extension];
		tally.count++;
		tally.bytes += static_cast<long long>(status.st_size);
	}
}

Strings findMatches::regularFiles() const {
	Strings paths;
	for(std::size_t index = 0; index < entries.size(); index++) {
		if(S_ISREG(modes[index])) paths.push_back(entries[index].path);
	}
	return paths;
}

std::string findMatches::summaryLine() const {
	std::string line = files.label();
	if(links.count() > 0 || !specials.isEmpty()) line = files.regularLabel() + specials.clause();
	if(folders > 0) line += ", " + quantity::readable(folders, "folder", "folders");
	if(links.count() > 0) line += ", " + links.label();
	line += ", " + byteSize::exact(files.bytes());
	if(extensions.empty()) return line;
	return line + "; by extension: " + extensionText();
}

// Most files first; between two with as many files, the larger.
std::string findMatches::extensionText() const {
	orderedMap<std::string, extensionTally> ranked = extensions;
	ranked.sort([](const auto& left, const auto& right) {
		if(left.second.count != right.second.count) return left.second.count > right.second.count;
		return left.second.bytes > right.second.bytes;
	});
	Strings texts;
	for(const auto& [extension, tally] : ranked) {
		if(texts.size() == EXTENSIONS_SHOWN) break;
		const std::string bytes = byteSize::exactWithin(tally.bytes);
		texts.push_back(extension + " " + std::to_string(tally.count) + " (" + bytes + ")");
	}
	if(ranked.size() > EXTENSIONS_SHOWN) texts.push_back(std::to_string(ranked.size() - EXTENSIONS_SHOWN) + " more");
	return text::join(", ", texts);
}

void findMatches::printRows(const crowdedFolders& crowd, std::size_t limit) const {
	std::unordered_set<std::string> crowdsShown;
	std::size_t rows = 0;
	const wallClock::keptZone untilPrinted;
	for(std::size_t index = 0; index < entries.size(); index++) {
		const std::string& path = entries[index].path;
		std::string folder = crowd.holding(path);
		if(folder.empty() && S_ISDIR(modes[index]) && crowd.isCrowded(path)) folder = path;
		if(!folder.empty() && !crowdsShown.insert(folder).second) continue;
		rows++;
		if(rows > limit) continue;
		if(folder.empty()) {
			printRow(index);
		} else {
			printCrowdRow(folder, crowd.tally(folder));
		}
	}
	if(rows > limit) ftReport::note(std::to_string(rows - limit) + " more; raise limit to see them");
}

void findMatches::printRow(std::size_t index) const {
	const auto& [path, bytes, modified, isFile] = entries[index];
	const mode_t mode = modes[index];
	std::string size = "-";
	std::string data = path;
	std::string mark;
	if(S_ISLNK(mode)) {
		const linkChain link = linkChain::of(path);
		mark = link.arrow();
		data += " -> " + link.firstTarget();
	} else if(isFile) {
		size = std::to_string(bytes);
		mark = allocatedSize::sparseMark(walkedEntry(path).status());
	}
	ftReport::row(rowStart(size, modified) + shownPath::marked(path) + mark + "\n",
		data + "\t" + size + "\n");
	if(S_ISREG(mode)) ftReport::file(path);
	if(S_ISDIR(mode)) ftReport::folder(path);
}
