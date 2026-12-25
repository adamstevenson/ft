#include "argParser.h"
#include "callerFolder.h"
#include "caseMisses.h"
#include "commands.h"
#include "currentFiles.h"
#include "fail.h"
#include "files.h"
#include "fileTree.h"
#include "ftReport.h"
#include "givenPath.h"
#include "pathGlob.h"
#include "shownPath.h"
#include "snapshotRestoration.h"
#include "snapshotStore.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>

namespace {
	const Strings ACTIONS = {"save", "list", "diff", "restore", "drop"};
	const std::string USAGE = "usage: ft snapshot [--label <text>] [--id <id>] save|list|diff|restore|drop [path...]";

	std::string stateWord(fileState state) {
		if(state == fileState::changed) return "changed";
		if(state == fileState::deleted) return "deleted";
		if(state == fileState::mode) return "mode";
		if(state == fileState::touched) return "touched";
		if(state == fileState::unread) return "unread";
		return "same";
	}

	std::string labelText(const savedSnapshot& snapshot) {
		if(snapshot.label.empty()) return "";
		return " \"" + snapshot.label + "\"";
	}

	std::string sizeText(const savedSnapshot& snapshot) {
		return quantity::of(snapshot.files.size(), "file", "files") + ", " + byteSize::exact(snapshot.bytes());
	}

	std::string ageOf(const savedSnapshot& snapshot) {
		return duration::age(wallClock::now() - snapshot.created);
	}

	int save(const Strings& paths, const std::string& label) {
		if(paths.empty()) fail("save needs paths: the files and folders to copy aside");
		caseMisses misses;
		const snapshotStore::namedPaths found = snapshotStore::pathsNamedBy(paths, misses);
		const auto [snapshot, vanished] = snapshotStore::save(found, label);
		ftReport::verdict("saved snapshot " + snapshot.id + labelText(snapshot)
			+ ": " + sizeText(snapshot) + ftReport::DONE);
		ftReport::row("", snapshot.id + "\n");
		misses.writeNote(pathGlob::caseSelector(misses));
		if(!found.links.empty()) {
			ftReport::note("left out "
				+ quantity::readable(std::ssize(found.links), "symbolic link", "symbolic links") + ": "
				+ briefList::ofPaths(found.links) + "; a snapshot keeps regular files only");
		}
		if(!vanished.empty()) {
			ftReport::note("left out, gone before it could be copied: " + briefList::ofPaths(vanished));
		}
		return FT_OK;
	}

	std::vector<snapshotFile> filesOf(const std::vector<savedSnapshot>& snapshots) {
		std::vector<snapshotFile> files;
		for(const savedSnapshot& snapshot : snapshots) {
			files.insert(files.end(), snapshot.files.begin(), snapshot.files.end());
		}
		return files;
	}

	// The snapshots of files under the caller's base; those of other folders are counted in a note.
	int listAll() {
		const std::vector<savedSnapshot> all = snapshotStore::all();
		const std::vector<savedSnapshot> snapshots = snapshotStore::underBase(all);
		const std::size_t others = all.size() - snapshots.size();
		const std::string elsewhere = quantity::of(others, "snapshot", "snapshots")
			+ " of other folders not listed; id reaches any of them";
		if(snapshots.empty() && others > 0) {
			return ftReport::noResult("no snapshot holds a file under " + callerFolder::path() + "; " + elsewhere);
		}
		if(snapshots.empty()) return ftReport::noResult("no snapshots in " + snapshotStore::root());
		ftReport::verdict(quantity::of(snapshots.size(), "snapshot", "snapshots") + ", newest first");
		if(others > 0) ftReport::note(elsewhere);
		const currentFiles now(filesOf(snapshots));
		for(const savedSnapshot& snapshot : snapshots) {
			const judgedFiles outcomes = now.judged(snapshot.files);
			const std::string changed = std::to_string(currentFiles::alteredCount(outcomes));
			const long long unread = currentFiles::unreadCount(outcomes);
			std::string differing = changed + " changed";
			if(unread > 0) differing += ", " + std::to_string(unread) + " cannot be read";
			const std::string shown = snapshot.id + "  " + text::padLeft(ageOf(snapshot), 8) + " ago  "
				+ text::padRight(sizeText(snapshot), 18)
				+ "  " + differing + labelText(snapshot) + "\n";
			const Strings data = {snapshot.id, wallClock::format("Y-m-d\\TH:i:s\\Z", snapshot.created, "UTC"),
				std::to_string(snapshot.files.size()),
				std::to_string(snapshot.bytes()), changed, snapshot.label};
			ftReport::row(shown, text::join("\t", data) + "\n");
		}
		return FT_OK;
	}

	// Each saved file that differs, with what that was judged on, then each file made since under the folders the
	// snapshot saved.
	int diff(const savedSnapshot& snapshot) {
		judgedFiles changes = currentFiles(snapshot.files).judged(snapshot.files);
		std::erase_if(changes, [](const judgedFile& outcome) { return outcome.state == fileState::same; });
		const Strings added = snapshotStore::added(snapshot);
		const std::string held = quantity::of(snapshot.files.size(), "file", "files");
		const std::string since = "snapshot " + snapshot.id + " (saved " + ageOf(snapshot) + " ago)";
		if(changes.empty() && added.empty()) {
			return ftReport::noResult("none of the " + held + " changed since " + since);
		}
		const long long altered = currentFiles::alteredCount(changes);
		const long long unread = currentFiles::unreadCount(changes);
		const long long touched = static_cast<long long>(changes.size()) - altered - unread;
		std::string verdict = std::to_string(altered) + " of " + held + " changed since " + since;
		if(unread > 0) verdict += "; " + std::to_string(unread) + " cannot be read, so not compared";
		if(touched > 0) verdict += "; " + std::to_string(touched) + " touched (mtime only)";
		if(!added.empty()) verdict += "; " + quantity::of(added.size(), "file", "files") + " added";
		ftReport::verdict(verdict);
		for(const judgedFile& change : changes) {
			const std::string shown = shownPath::of(change.file.path);
			const std::string word = stateWord(change.state);
			ftReport::row(text::padRight(word, 8) + " " + shown + change.detail() + "\n", shown + "\t" + word + "\n");
			if(change.state != fileState::deleted) ftReport::file(change.file.path);
		}
		for(const std::string& path : added) {
			const std::string shown = shownPath::of(path);
			const std::string size = byteSize::exactWithin(files::size(path));
			ftReport::row("added    " + shown + " (new since the snapshot, " + size + ")\n", shown + "\tadded\n");
			ftReport::file(path);
		}
		return FT_OK;
	}

	bool isAtOrUnder(const std::string& path, const Strings& places) {
		return std::any_of(places.begin(), places.end(),
			[&](const std::string& place) { return files::isAtOrInside(path, place); });
	}

	// The snapshot's files, or those at or under the paths given.
	std::vector<snapshotFile> selected(const savedSnapshot& snapshot, const Strings& given) {
		if(given.empty()) return snapshot.files;
		Strings wanted;
		for(const std::string& path : given) wanted.push_back(fileTree::located(givenPath::tidy(path)));
		std::vector<snapshotFile> chosen = snapshot.files;
		std::erase_if(chosen, [&](const snapshotFile& file) { return !isAtOrUnder(file.path, wanted); });
		if(chosen.empty()) fail("snapshot " + snapshot.id + " holds no file at " + briefList::ofPaths(wanted));
		return chosen;
	}

	int drop(const savedSnapshot& snapshot) {
		const std::string problem = fileTree::removeTree(snapshot.folder);
		if(!problem.empty()) fail("cannot drop snapshot " + snapshot.id + ": " + problem);
		ftReport::verdict("dropped snapshot " + snapshot.id + labelText(snapshot)
			+ ": " + sizeText(snapshot) + ftReport::DONE);
		ftReport::row("", snapshot.id + "\n");
		return FT_OK;
	}

	class snapshotCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::snapshot() {
	return std::make_unique<snapshotCommand>();
}

std::string snapshotCommand::name() const {
	return "snapshot";
}

std::string snapshotCommand::summary() const {
	return "copy files aside before a risky change, see what changed since, and put them back";
}

std::string snapshotCommand::helpText() const {
	return "usage: ft snapshot [--label <text>] save <path...>\n"
		"       ft snapshot list\n"
		"       ft snapshot [--id <id>] diff\n"
		"       ft snapshot --id <id> restore [path...]\n"
		"       ft snapshot --id <id> drop\n\n"
		"save copies the files the paths name (folders whole, less .git folders; symlinks left out) to\n"
		"$XDG_STATE_HOME/ft/snapshots and prints the snapshot's id. list, and diff with no id, see only\n"
		"the snapshots of files under the working folder. diff (default: the newest) says which files\n"
		"changed since and on what basis, and which were added under the folders saved. restore writes\n"
		"back only the files that differ, all of them or those under the paths given, and reports each;\n"
		"files made since are left alone, and nothing is written through a folder that has become a link.\n"
		"An id may be shortened to any unique prefix.\n\n"
		+ argParser::optionsHelp(spec());
}

Json snapshotCommand::spec() const {
	return Json::object({
		{"tool", "snapshot"},
		{"input", nullptr},
		{"data", "id; list: id, created ISO, files, bytes, changed, label; diff and restore: path, status"},
		{"examples", Json::list({Json::object({{"args", Strings{"save", "{dir}/notes.txt"}}, {"expect", "result"}})})},
		{"description", "Copy files aside before a risky change (cp -a f f.bak): "
			"action=\"save\" paths=[...] gives an id; \"list\"; \"diff\" names what changed since; "
			"\"restore\" id=... writes back only the files that differ; \"drop\"."},
		{"records", true},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"params", Json::object({
			{"action", Json::object({{"type", "string"}, {"cli", "positional"}, {"required", true}, {"terse", true},
				{"enum", ACTIONS}, {"description", "save, list, diff, restore or drop"}})},
			{"paths", Json::object({{"type", "array"}, {"cli", "positional"}, {"path", true},
				{"description", "save: what to copy; restore: only these"}})},
			{"id", Json::object({{"type", "string"}, {"cli", "--id"},
				{"description", "The snapshot, or a prefix of its id"}})},
			{"label", Json::object({{"type", "string"}, {"cli", "--label"}, {"placeholder", "text"},
				{"description", "save: a note to know it by"}})},
		})},
	});
}

int snapshotCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = parsed.flags;
	if(parsed.positional.empty()) fail(USAGE);
	const std::string& action = parsed.positional[0];
	const Strings paths(parsed.positional.begin() + 1, parsed.positional.end());
	if(action == "save") return save(paths, flags.text("--label"));
	if(action == "list") return listAll();
	if(action == "diff") return diff(snapshotStore::find(flags.text("--id")));
	if(action != "restore" && action != "drop") fail(USAGE);
	if(flags.text("--id").empty()) fail(action + " needs id, the snapshot to " + action + "; list shows them");
	const savedSnapshot snapshot = snapshotStore::find(flags.text("--id"));
	if(action == "restore") return snapshotRestoration(snapshot, selected(snapshot, paths)).run();
	return drop(snapshot);
}
