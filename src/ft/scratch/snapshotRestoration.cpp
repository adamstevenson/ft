#include "snapshotRestoration.h"

#include "atomicFile.h"
#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "pathKind.h"
#include "shownPath.h"
#include "wording.h"

#include <ranges>

namespace {
	// "symlink to /etc/hostname", "named pipe".
	std::string kindOf(const std::string& path, const struct stat& status) {
		const std::string kind = pathKind::word(status);
		if(!pathKind::isLink(status)) return kind;
		return kind + " to " + shownPath::onOneLine(files::linkTarget(path).value_or(""));
	}
}

snapshotRestoration::snapshotRestoration(const savedSnapshot& snapshot, const std::vector<snapshotFile>& files)
	: snapshot(snapshot), outcomes(currentFiles(files).judged(files)) {}

int snapshotRestoration::run() {
	writeBackAltered();
	const std::string total = quantity::of(outcomes.size(), "file", "files");
	if(restored.empty()) {
		return ftReport::noResult("all " + total + " already match snapshot " + snapshot.id + "; nothing written");
	}
	ftReport::verdict("restored " + std::to_string(restored.size()) + " of " + total + " from snapshot " + snapshot.id
		+ ftReport::DONE);
	for(const judgedFile& outcome : outcomes) show(outcome);
	if(!privateFolders.empty()) {
		ftReport::note("made again with mode 700, as the mode the folder had is not known or cannot be set: "
			+ briefList::ofPaths(privateFolders));
	}
	if(!ownerNotes.empty()) ftReport::note(briefList::of(ownerNotes));
	return FT_OK;
}

void snapshotRestoration::writeBackAltered() {
	std::optional<ftError> error;
	for(const judgedFile& outcome : outcomes) {
		if(!snapshotFile::isAltered(outcome.state)) continue;
		error = failureOf([&]() { writeBack(outcome.file); });
		if(error) break;
		restored.push_back(outcome.file.path);
	}
	giveFolderModes();
	if(error) failStopped(error->message);
}

void snapshotRestoration::writeBack(const snapshotFile& file) {
	const std::string link = file.linkAbove();
	if(!link.empty()) {
		fail(shownPath::of(link) + " is now a link to " + files::linkTarget(link).value_or("")
			+ ", and nothing is restored through one");
	}
	makeFolder(files::folderOf(file.path));
	const std::optional<struct stat> status = files::linkStatus(file.path);
	if(status && pathKind::isFile(*status) && status->st_nlink > 1) {
		otherNames[file.path] = static_cast<long long>(status->st_nlink) - 1;
	}
	if(status && !pathKind::isFile(*status)) replaced[file.path] = kindOf(file.path, *status);
	const std::string ownerNote = atomicFile::copy(snapshot.blob(file), file.path, static_cast<mode_t>(file.mode));
	if(!ownerNote.empty()) ownerNotes.push_back(ownerNote);
}

// Each is private until all is written, as one that is to be read-only takes no file.
void snapshotRestoration::makeFolder(const std::string& folder) {
	Strings missing;
	std::string above = folder;
	while(!files::isFolder(above) && files::folderOf(above) != above) {
		missing.push_back(above);
		above = files::folderOf(above);
	}
	for(const std::string& made : missing | std::views::reverse) {
		if(!files::makeFolder(made, 0700)) fail("cannot create " + made + ": " + files::lastProblem());
		madeFolders.push_back(made);
	}
}

void snapshotRestoration::giveFolderModes() {
	for(const std::string& folder : madeFolders | std::views::reverse) {
		const long long* mode = snapshot.folderModes.find(folder);
		if(mode == nullptr || !files::setMode(folder, static_cast<mode_t>(*mode))) privateFolders.push_back(folder);
	}
}

void snapshotRestoration::failStopped(const std::string& problem) const {
	Strings left;
	for(const judgedFile& outcome : outcomes) {
		if(snapshotFile::isAltered(outcome.state)) left.push_back(outcome.file.path);
	}
	left.erase(left.begin(), left.begin() + static_cast<std::ptrdiff_t>(restored.size()));
	std::string message = problem + "; restored " + std::to_string(restored.size()) + " of "
		+ quantity::of(outcomes.size(), "file", "files") + " from snapshot " + snapshot.id;
	if(!restored.empty()) message += " (" + briefList::ofPaths(restored) + ")";
	fail(message + "; not restored: " + briefList::ofPaths(left));
}

void snapshotRestoration::show(const judgedFile& outcome) const {
	const std::string shown = shownPath::of(outcome.file.path);
	ftReport::file(outcome.file.path);
	if(snapshotFile::isAltered(outcome.state)) {
		ftReport::row("restored  " + shown + " (" + reasonFor(outcome) + ")\n", shown + "\trestored\n");
	} else {
		ftReport::row("unchanged " + shown + "\n", shown + "\tunchanged\n");
	}
}

std::string snapshotRestoration::reasonFor(const judgedFile& outcome) const {
	std::string reason = "its mode had changed";
	if(outcome.state == fileState::changed) reason = "it had changed";
	if(outcome.state == fileState::deleted) reason = "it had been deleted";
	if(outcome.state == fileState::unread) reason = "it could not be read";
	if(const std::string* kind = replaced.find(outcome.file.path)) {
		reason = "it had become a " + *kind + ", now replaced";
	}
	if(const long long* others = otherNames.find(outcome.file.path)) {
		reason += "; no longer a hard link: " + quantity::of(*others, "other name is", "other names are")
			+ " now a file apart";
	}
	return reason;
}
