#include "allocatedSize.h"
#include "commands.h"
#include "diskTally.h"
#include "distinctPlaces.h"
#include "fail.h"
#include "files.h"
#include "fileSelection.h"
#include "fileTree.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "givenFiles.h"
#include "linkChain.h"
#include "numbers.h"
#include "openFiles.h"
#include "pastMoment.h"
#include "pathGlob.h"
#include "shownPath.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>
#include <optional>

namespace {
	constexpr long long DEFAULT_LIMIT = 15;
	const std::string UNSEEN_HINT = "all=true counts it";
	const std::string OVERLAP = "the paths overlap: each row counts all under its path, the total every file once";

	std::string deletedWords() {
		return " is held by deleted files still open" + toolMentions::advice(" (ft_ps deleted=true)");
	}

	std::string fileCount(long long count) {
		return quantity::readable(count, "file", "files");
	}

	std::string share(long long part, long long whole) {
		if(whole <= 0) return "-";
		const double percent = 100.0 * static_cast<double>(part) / static_cast<double>(whole);
		return std::to_string(static_cast<long long>(numbers::rounded(percent))) + "%";
	}

	// The answer on what a walk counted under the paths measured.
	class duReport {
	public:
		duReport(const Strings& roots, const diskTally& tally, const fileSelection& selection, spaceMeasure measure);
		// The exit code.
		int print(const caseMisses& globCaseMisses) const;

	private:
		const Strings& roots;
		const diskTally& tally;
		const fileSelection& selection;
		spaceMeasure measure;
		std::vector<spaceEntry> entries;
		bool ranksByDisk;
		bool sharesOneParent;
		std::string where;

		std::string unseenWords(long long deleted) const;
		std::string nothingSentence() const;
		std::string sentence() const;
		void entryRows() const;
		void largestRows() const;
		void diskOrderNote() const;
		void moreNote(long long count) const;
		void nothingAddedNote() const;
		Strings linkWords() const;
		std::string entryName(const spaceEntry& entry) const;
		std::string rowName(const spaceEntry& entry) const;
		std::string otherMeasure(const spaceTally& space) const;
	};

	bool haveOneParent(const Strings& paths) {
		Strings parents;
		for(const std::string& path : paths) parents.push_back(files::folderOf(files::resolved(path).value_or("")));
		return std::all_of(parents.begin(), parents.end(),
			[&](const std::string& parent) { return parent == parents[0]; });
	}

	// The space under the paths no walk can see: deleted files a process still holds open.
	long long deletedBytes(const Strings& roots) {
		return openFiles::keptBytes(openFiles::scan().deleted(pathScope::under(roots)));
	}

	class duCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	spaceMeasure measureFrom(const std::string& by) {
		if(by == "apparent") return &spaceTally::bytes;
		if(by == "disk") return &spaceTally::disk;
		fail("--by takes apparent or disk, not " + by);
	}

	// A path given as a link that leads somewhere is measured there, since naming it asks for that.
	std::string measuredPath(const std::string& path, diskTally& tally) {
		if(!files::isLink(path)) return path;
		const linkChain chain = linkChain::of(path);
		if(chain.isMagic()) {
			tally.addFollowedRoot(path, chain.firstTarget());
			return path;
		}
		const std::optional<std::string> target = files::resolved(path);
		if(!target) return path;
		tally.addFollowedRoot(path, *target);
		return *target;
	}

	// A folder is always walked and counted; any other entry only when the selection picks it.
	bool isSelected(fileSelection& selection, const walkedEntry& entry) {
		return entry.isFolder() || selection.accepts(entry);
	}

	// One folder: each of its entries is ranked.
	void measureEntriesOf(const std::string& root, diskTally& tally, fileSelection& selection) {
		selection.walk().stayOnFilesystemOf(root);
		const std::size_t prefixLength = text::trimRight(root, "/").size() + 1;
		selection.walk().entries(root, [&](const walkedEntry& met) {
			if(!isSelected(selection, met)) return;
			const std::string entry = met.path().substr(0, met.path().find('/', prefixLength));
			if(entry == met.path()) tally.addEntry(entry, met.isFolder());
			tally.add(entry, met);
		});
	}

	// Several paths, or a file: each is ranked as a whole, a file only when the selection picks it. A /proc link given
	// by name (a deleted file a process holds) is judged and measured as the file it reaches.
	void measureWhole(const std::string& root, diskTally& tally, fileSelection& selection) {
		struct stat status = walkedEntry(root).status();
		if(S_ISLNK(status.st_mode) && linkChain::of(root).isMagic()) status = files::status(root).value_or(status);
		const bool isFolder = S_ISDIR(status.st_mode);
		if(!isSelected(selection, walkedEntry(root, status))) return;
		tally.addEntry(root, isFolder);
		if(!isFolder) {
			tally.add(root, root, status);
			return;
		}
		selection.walk().stayOnFilesystemOf(root);
		selection.walk().entries(root, [&](const walkedEntry& met) {
			if(isSelected(selection, met)) tally.add(root, met);
		});
	}
}

commands::Made commands::du() {
	return std::make_unique<duCommand>();
}

std::string duCommand::name() const {
	return "du";
}

std::string duCommand::summary() const {
	return "what takes the space under a folder: its largest entries and files, with shares";
}

std::string duCommand::helpText() const {
	return "usage: ft du [--limit <n>] [--newer <when>] [--by apparent|disk] [--name <glob>] [--iname <glob>] "
		"[--size +N|-N|N]\n"
		"             [--type f|d|l] [--exclude <glob>] [--all] <path...>\n\n"
		"Says in one sentence how much is under the path and where most of it is, then ranks the\n"
		"folder's entries by size with share and file count, then the largest files anywhere beneath.\n"
		"Several paths are ranked against each other. Sizes are apparent sizes, with the space on disk\n"
		"beside an entry where the two differ (a sparse file), and --by disk ranks by that; a hard-linked file\n"
		"counts once; a symlink is never followed nor counted, but listed in a note; a path given as a\n"
		"link is measured where it leads. The walk stays on one filesystem and skips .git unless --all.\n"
		"name, iname, size, type and exclude count only the files ft find would pick.\n\n"
		+ argParser::optionsHelp(spec());
}

Json duCommand::spec() const {
	const Json params = Json::object({
		{"paths", sharedParams::param("paths",
			Json::object({{"cli", "positional"}, {"path", true}, {"required", true}}))},
		{"limit", Json::object({{"type", "integer"}, {"cli", "--limit"}, {"placeholder", "n"},
			{"description", "Rows per list (default " + std::to_string(DEFAULT_LIMIT) + ")"}})},
		{"newer", Json::object({{"type", "string"}, {"cli", "--newer"}, {"placeholder", "when"}, {"bare", true},
			{"description", "Age (2h, 3d) or date: count only files changed since"}})},
		{"by", Json::object({{"type", "string"}, {"cli", "--by"}, {"placeholder", "measure"}, {"bare", true},
			{"terse", true}, {"enum", Strings{"apparent", "disk"}}, {"description", "apparent (default) or disk"}})},
	});
	return Json::object({
		{"tool", "du"},
		{"input", "paths"},
		{"coveredParams", Json::object({{"recursive", sharedParams::alwaysOn(
			"dropped recursive=true: ft_du always counts every folder below")}})},
		{"data", "path, bytes, files"},
		{"examples", Json::list({Json::object({{"args", Strings{"{dir}"}}, {"expect", "result"}})})},
		{"description", "What takes the space under a folder (du -sh * | sort -h): a sentence, entries by size with"
			" share and file count, then the largest files. newer=2h counts only recent changes; "
			+ toolMentions::advice("ft_find's ") + "name, iname, size, type, exclude pick the files."},
		{"params", params.with(fileSelection::params("Count .git too"))},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int duCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = parsed.flags;
	if(parsed.positional.empty()) fail("usage: ft du [flags] <path...>");
	const spaceMeasure measure = measureFrom(flags.text("--by", "apparent"));
	const long long limit = std::max(1LL, flags.integer("--limit", DEFAULT_LIMIT));
	std::optional<timeBound> since;
	if(flags.has("--newer")) since = timeBound::from(flags.text("--newer"), "--newer");
	fileSelection selection = fileSelection::shared(flags, {".git"});
	diskTally tally(since, static_cast<std::size_t>(limit));
	Strings roots;
	caseMisses globCaseMisses;
	for(const std::string& path : givenFiles::existing(parsed.positional, globCaseMisses, selection.excludes())) {
		roots.push_back(measuredPath(path, tally));
	}
	if(roots.size() == 1 && fileTree::isFolder(roots[0])) {
		measureEntriesOf(roots[0], tally, selection);
	} else {
		tally.rankGivenPaths();
		if(distinctPlaces::overlap(roots)) tally.allowOverlap();
		for(const std::string& root : roots) measureWhole(root, tally, selection);
	}
	// Exclude can leave nothing of the globs given, and the answer then names them.
	if(roots.empty()) roots = parsed.positional;
	return duReport(roots, tally, selection, measure).print(globCaseMisses);
}

duReport::duReport(const Strings& roots, const diskTally& tally, const fileSelection& selection, spaceMeasure measure)
	: roots(roots), tally(tally), selection(selection), measure(measure), entries(tally.entriesBy(measure)),
	ranksByDisk(measure == &spaceTally::disk), sharesOneParent(haveOneParent(roots)) {
	Strings shown;
	for(const std::string& root : roots) shown.push_back(shownPath::marked(root));
	where = briefList::of(shown);
}

int duReport::print(const caseMisses& globCaseMisses) const {
	const long long deleted = deletedBytes(roots);
	const std::string caseSelector = pathGlob::caseSelector(globCaseMisses);
	if(entries.empty()) {
		return ftReport::noResult(nothingSentence() + selection.unmatchedWords() + unseenWords(deleted)
			+ selection.caseClause() + globCaseMisses.clause(caseSelector));
	}
	ftReport::verdict(sentence() + selection.unmatchedWords());
	selection.writeCaseNote();
	entryRows();
	largestRows();
	if(!ranksByDisk) diskOrderNote();
	if(tally.allowsOverlap()) ftReport::note(OVERLAP);
	nothingAddedNote();
	selection.walk().notes(UNSEEN_HINT);
	for(const std::string& words : linkWords()) ftReport::note(words);
	if(deleted > 0) ftReport::note(byteSize::label(deleted) + " more" + deletedWords());
	if(selection.narrows()) ftReport::note("counted only files matching " + selection.described());
	globCaseMisses.writeNote(caseSelector);
	return FT_OK;
}

std::string duReport::unseenWords(long long deleted) const {
	std::string unseen = selection.walk().unseenWords(UNSEEN_HINT);
	for(const std::string& words : linkWords()) unseen += "; " + words;
	if(deleted > 0) unseen += "; " + byteSize::label(deleted) + deletedWords();
	return unseen;
}

// A folder that could not be read is never said to hold no files: what it holds is unknown.
std::string duReport::nothingSentence() const {
	std::string matching;
	if(selection.narrows()) matching = " matching " + selection.described();
	if(!tally.since && !selection.walk().unreadable().empty()) {
		return "no file" + matching + " counted under " + where + ", but the folders it could not read may hold some";
	}
	if(!tally.since && selection.narrows()) return "no file" + matching + " under " + where;
	if(!tally.since) return "nothing under " + where + ": it holds no files";
	return "nothing" + matching + " under " + where + " changed since " + pastMoment::shown(tally.since->second())
		+ " (" + byteSize::exactWithin(tally.total().bytes) + " in " + fileCount(tally.total().files) + ")";
}

// "358400 bytes in 5 files under du/ (2 folders); 86% in big/"
std::string duReport::sentence() const {
	const spaceTally& counted = tally.counted();
	std::string amount = byteSize::exact(counted.*measure);
	if(ranksByDisk) amount += " on disk";
	std::string files = fileCount(counted.files);
	const bool saysKinds = tally.names().sharesNames() || !tally.links().empty() || !tally.specials().isEmpty();
	if(!tally.since && saysKinds) files = tally.names().regularLabel() + tally.specials().clause();
	std::string text = amount + " in " + files;
	if(!tally.since) {
		text += " under " + where + " (" + quantity::readable(tally.folders(), "folder", "folders") + ")";
	} else {
		text += " changed since " + pastMoment::shown(tally.since->second()) + " under " + where
			+ ", of " + byteSize::exact(tally.total().bytes)
			+ " in " + fileCount(tally.total().files);
	}
	const spaceEntry& biggest = entries[0];
	return text + "; " + share(biggest.space.*measure, counted.*measure) + " in " + entryName(biggest);
}

void duReport::entryRows() const {
	ftReport::label("largest entries:\n");
	const std::size_t shownRows = std::min(entries.size(), tally.keep);
	for(std::size_t index = 0; index < shownRows; index++) {
		const spaceEntry& entry = entries[index];
		const long long amount = entry.space.*measure;
		const std::string shown = text::format("%9lld  %4s  %-11s  ", amount,
			share(amount, tally.counted().*measure).c_str(), fileCount(entry.space.files).c_str())
			+ rowName(entry) + otherMeasure(entry.space);
		ftReport::row(shown + "\n",
			entry.path + "\t" + std::to_string(amount) + "\t" + std::to_string(entry.space.files) + "\n");
		if(!entry.isFolder) ftReport::file(entry.path);
	}
	moreNote(static_cast<long long>(entries.size()));
}

// Shown, and named for a pipe:"files" step, but not data: the entries already hold these bytes,
// and a sum over the data would count them twice.
void duReport::largestRows() const {
	ftReport::label("largest files:\n");
	for(const spaceEntry& file : tally.largestFilesBy(measure)) {
		const long long amount = file.space.*measure;
		ftReport::label(text::format("%9lld  %4s  ", amount, share(amount, tally.counted().*measure).c_str())
			+ shownPath::of(file.path)
			+ otherMeasure(file.space) + "\n");
		ftReport::file(file.path);
	}
	moreNote(tally.counted().files);
}

void duReport::moreNote(long long count) const {
	const long long more = count - static_cast<long long>(tally.keep);
	if(more > 0) ftReport::note(std::to_string(more) + " more; raise limit to see them");
}

// "ranked by space on disk, dense.bin/ comes first (1572864 bytes, 1.5MB on disk; sparse.img/ takes 0 bytes); by=disk
// ranks so": said only when the disk would put another entry first, as a sparse file makes it.
void duReport::diskOrderNote() const {
	const spaceEntry byDisk = tally.entriesBy(&spaceTally::disk)[0];
	const spaceEntry& byBytes = entries[0];
	if(byDisk.space.disk <= byBytes.space.disk) return;
	ftReport::note("ranked by space on disk, " + entryName(byDisk) + " comes first ("
		+ byteSize::exactWithin(byDisk.space.disk) + " on disk; " + entryName(byBytes) + " takes "
		+ byteSize::exactWithin(byBytes.space.disk) + "); by=disk ranks so");
}

// "day2/ adds nothing: its files are hard links counted in another row": why a path given has a row of 0 files.
void duReport::nothingAddedNote() const {
	Strings shown;
	for(const spaceEntry& entry : entries) {
		if(entry.space.files == 0 && entry.countedElsewhere > 0) shown.push_back(rowName(entry));
	}
	if(shown.empty()) return;
	std::string reason = " adds nothing: its files are hard links counted in another row";
	if(shown.size() > 1) reason = " add nothing: their files are hard links counted in other rows";
	ftReport::note(briefList::of(shown) + reason);
}

// "app is a link; measured where it leads, srv/app" and "2 links not followed: a, b".
Strings duReport::linkWords() const {
	Strings words;
	for(const auto& [link, target] : tally.followedRoots()) {
		words.push_back(shownPath::of(link) + " is a link; measured where it leads, " + shownPath::of(target));
	}
	const Strings& links = tally.links();
	if(links.empty()) return words;
	const std::string count = quantity::readable(std::ssize(links), "link", "links");
	words.push_back(count + " not followed: " + briefList::ofPaths(links));
	return words;
}

// An entry by its own name ("big/") when one folder was measured, or several in one folder, whose names cannot
// clash; else as shown. A task asks for a folder by name, and a path copied from the reply is not one.
std::string duReport::entryName(const spaceEntry& entry) const {
	if(!sharesOneParent) return shownPath::marked(entry.path);
	const std::string name = shownPath::onOneLine(files::nameOf(entry.path));
	if(entry.isFolder) return name + "/";
	return name;
}

// A row's entry: by its own name when several folders of one parent were measured, as the verdict names it;
// else as shown, the row giving the path the verdict leaves to its "under".
std::string duReport::rowName(const spaceEntry& entry) const {
	if(roots.size() > 1 && sharesOneParent) return entryName(entry);
	return shownPath::marked(entry.path);
}

// "  (0 bytes on disk)" after an apparent size the disk does not match, or "  (67108864 bytes, 64MB
// apparent)" after a space on disk; '' where the two agree, as they do for most entries.
std::string duReport::otherMeasure(const spaceTally& space) const {
	if(!allocatedSize::differs(space.bytes, space.disk, space.files)) return "";
	if(ranksByDisk) return "  (" + byteSize::exactWithin(space.bytes) + " apparent)";
	return "  (" + byteSize::exactWithin(space.disk) + " on disk)";
}
