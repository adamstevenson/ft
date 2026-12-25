#include "snapshotStore.h"

#include "absentPaths.h"
#include "atomicFile.h"
#include "callerFolder.h"
#include "descent.h"
#include "fail.h"
#include "files.h"
#include "fileTree.h"
#include "givenFiles.h"
#include "hash.h"
#include "json.h"
#include "pathKind.h"
#include "regex.h"
#include "shownPath.h"
#include "stateFolder.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <tuple>

namespace {
	constexpr std::size_t MAX_FILES = 5000;
	constexpr long long MAX_BYTES = 536870912;
	constexpr std::size_t SHOWN_IDS = 5;
	const std::string MANIFEST = "manifest.json";
	const std::string BLOBS = "/blobs";
	// The copy being made, in the folder of blobs.
	const std::string INCOMING = "/incoming";
	const std::string ID = "~^\\d{8}-\\d{6}-[0-9a-f]{4}$~";
	// Far longer than a save takes.
	constexpr long long UNFINISHED_SECONDS = 3600;

	using openFolders = descent<std::string, std::string>;

	// Adds a regular file or a symlink. What a folder holds comes next on the way.
	void gatherOne(const std::string& path, snapshotStore::namedPaths& found, openFolders& way) {
		if(files::isLink(path)) {
			found.links.push_back(path);
		} else if(files::isFile(path)) {
			found.files.push_back(fileTree::located(path));
		} else if(files::isFolder(path)) {
			way.enter(path, fileTree::entries(path));
		}
	}

	// Adds the regular files and symlinks at or under a path, folders named .git left out.
	void gather(const std::string& path, snapshotStore::namedPaths& found) {
		openFolders way;
		gatherOne(path, found, way);
		while(way.next()) {
			const std::string entry = way.folder() + "/" + way.entry();
			if(way.entry() != ".git" || !fileTree::isFolder(entry)) gatherOne(entry, found, way);
		}
	}

	// Two of the paths given may name one file.
	void dropRepeats(Strings& paths) {
		std::set<std::string> seen;
		std::erase_if(paths, [&](const std::string& path) { return !seen.insert(path).second; });
	}

	void requireWithinLimits(const Strings& paths) {
		if(paths.empty()) fail("the paths name no regular files to snapshot");
		long long bytes = 0;
		for(const std::string& path : paths) bytes += files::size(path);
		if(paths.size() <= MAX_FILES && bytes <= MAX_BYTES) return;
		fail("the paths name " + quantity::of(paths.size(), "file", "files") + ", " + byteSize::label(bytes)
			+ "; a snapshot holds at most " + std::to_string(MAX_FILES) + " files and " + byteSize::label(MAX_BYTES)
			+ ", so name fewer paths");
	}

	// Copies one file in, then describes the copy, so the hash and size are those of the bytes kept even when the file
	// changes meanwhile.
	snapshotFile keep(const std::string& path, const std::string& blobs) {
		const std::string incoming = blobs + INCOMING;
		if(!files::copy(path, incoming)) fail("cannot copy " + shownPath::of(path) + ": " + files::lastProblem());
		const std::optional<std::string> hash = hash::ofFile(incoming, "sha256");
		const std::optional<struct stat> status = files::status(path);
		if(!hash || !status) fail("cannot copy " + shownPath::of(path) + ": " + files::lastProblem());
		const std::string blob = blobs + "/" + *hash;
		if(!files::rename(incoming, blob)) fail("cannot copy " + shownPath::of(path) + ": " + files::lastProblem());
		return {path, files::size(blob), *hash, pathKind::modeOf(*status), status->st_mtime};
	}

	// A folder without a manifest that nothing was copied into for a while: the save that made it was ended by a
	// signal.
	bool isAbandoned(const std::string& folder) {
		if(!regex::matches(ID, files::nameOf(folder)) || files::exists(folder + "/" + MANIFEST)) return false;
		const long long touched = std::max(files::modified(folder), files::modified(folder + BLOBS));
		return touched < wallClock::now() - UNFINISHED_SECONDS;
	}

	void removeAbandoned(const std::string& root) {
		for(const std::string& name : files::names(root).value_or(Strings())) {
			if(isAbandoned(root + "/" + name)) fileTree::removeTree(root + "/" + name);
		}
	}

	orderedMap<std::string, long long> modesAbove(const std::vector<snapshotFile>& files) {
		orderedMap<std::string, long long> modes;
		for(const snapshotFile& file : files) {
			std::string folder = files::folderOf(file.path);
			while(!modes.has(folder)) {
				if(const auto status = files::status(folder)) modes[folder] = pathKind::modeOf(*status);
				if(folder == files::folderOf(folder)) break;
				folder = files::folderOf(folder);
			}
		}
		return modes;
	}

	Json manifestOf(const savedSnapshot& snapshot) {
		Json listed = Json::list();
		for(const snapshotFile& file : snapshot.files) {
			listed.push(Json::object({{"path", file.path}, {"size", file.size}, {"sha256", file.sha256},
				{"mode", file.mode}, {"mtime", file.modified.value_or(0)}}));
		}
		Json folderModes = Json::list();
		for(const auto& [path, mode] : snapshot.folderModes) {
			folderModes.push(Json::object({{"path", path}, {"mode", mode}}));
		}
		return Json::object({{"id", snapshot.id}, {"label", snapshot.label},
			{"created", snapshot.created}, {"microsecond", snapshot.microsecond}, {"folders", snapshot.folders},
			{"folderModes", folderModes}, {"files", listed}});
	}

	// Nothing for a folder that holds no snapshot.
	std::optional<savedSnapshot> snapshotIn(const std::string& folder) {
		const std::optional<std::string> json = files::read(folder + "/" + MANIFEST);
		if(!json) return std::nullopt;
		const Json manifest = Json::parse(*json).value;
		if(!manifest["files"].isList()) return std::nullopt;
		savedSnapshot snapshot;
		snapshot.id = manifest["id"].text();
		snapshot.label = manifest["label"].text();
		snapshot.created = manifest["created"].integer();
		snapshot.microsecond = manifest["microsecond"].integer();
		snapshot.folders = manifest["folders"].texts();
		snapshot.folder = folder;
		for(const Json& above : manifest["folderModes"].items()) {
			snapshot.folderModes[above["path"].text()] = above["mode"].integer();
		}
		for(const Json& file : manifest["files"].items()) {
			std::optional<long long> modified;
			if(file.has("mtime")) modified = file["mtime"].integer();
			snapshot.files.push_back({file["path"].text(), file["size"].integer(), file["sha256"].text(),
				file["mode"].integer(), modified});
		}
		return snapshot;
	}
}

std::string snapshotFile::linkAbove() const {
	std::string folder = files::folderOf(path);
	while(folder != files::folderOf(folder)) {
		if(files::isLink(folder)) return folder;
		folder = files::folderOf(folder);
	}
	return "";
}

std::string snapshotFile::detail(fileState state) const {
	if(state == fileState::touched) return " (mtime only, content same)";
	const std::string link = linkAbove();
	if(!link.empty()) return " (" + shownPath::of(link) + " is now a link)";
	const std::optional<struct stat> status = files::linkStatus(path);
	if(!status) return "";
	if(state == fileState::deleted) return " (now a " + pathKind::word(*status) + ")";
	if(state == fileState::mode) {
		return text::format(" (mode %llo -> %o, content same)",
			static_cast<unsigned long long>(mode), pathKind::modeOf(*status));
	}
	if(status->st_size == size) return " (same size, content differs)";
	return " (size changed, " + byteSize::exactWithin(size) + " -> " + byteSize::exactWithin(status->st_size) + ")";
}

long long savedSnapshot::bytes() const {
	long long total = 0;
	for(const snapshotFile& file : files) total += file.size;
	return total;
}

std::string snapshotStore::root() {
	return stateFolder::of("snapshots");
}

std::vector<savedSnapshot> snapshotStore::all() {
	std::vector<savedSnapshot> snapshots;
	if(!files::isFolder(root())) return snapshots;
	for(const std::string& id : fileTree::entries(root())) {
		std::optional<savedSnapshot> snapshot = snapshotIn(root() + "/" + id);
		if(snapshot) snapshots.push_back(std::move(*snapshot));
	}
	std::sort(snapshots.begin(), snapshots.end(), [](const savedSnapshot& left, const savedSnapshot& right) {
		return std::tie(left.created, left.microsecond, left.id) > std::tie(right.created, right.microsecond, right.id);
	});
	return snapshots;
}

std::vector<savedSnapshot> snapshotStore::underBase(std::vector<savedSnapshot> snapshots) {
	const std::string base = files::resolved(callerFolder::path()).value_or("");
	std::erase_if(snapshots, [&](const savedSnapshot& snapshot) {
		return std::none_of(snapshot.files.begin(), snapshot.files.end(),
			[&](const snapshotFile& file) { return files::isInside(file.path, base); });
	});
	return snapshots;
}

savedSnapshot snapshotStore::find(const std::string& id) {
	const std::vector<savedSnapshot> snapshots = all();
	if(snapshots.empty()) fail("no snapshots in " + root() + "; action save makes one");
	if(id.empty()) {
		const std::vector<savedSnapshot> mine = underBase(snapshots);
		if(!mine.empty()) return mine[0];
		fail("no snapshot holds a file under " + callerFolder::path() + " (" + std::to_string(snapshots.size())
			+ " of other folders); id names one of those, or save makes one here");
	}
	std::vector<savedSnapshot> matches;
	Strings newest;
	for(const savedSnapshot& snapshot : snapshots) {
		if(text::startsWith(snapshot.id, id)) matches.push_back(snapshot);
		if(newest.size() < SHOWN_IDS) newest.push_back(snapshot.id);
	}
	if(matches.size() == 1) return matches[0];
	if(!matches.empty()) fail(id + " matches " + std::to_string(matches.size()) + " snapshots; give more of the id");
	fail("no snapshot " + id + "; the newest are " + text::join(", ", newest));
}

snapshotStore::namedPaths snapshotStore::pathsNamedBy(const Strings& given, caseMisses& misses) {
	namedPaths found;
	Strings named;
	for(const std::string& path : givenFiles::expandInto(given, misses)) {
		if(!fileTree::occupied(path)) fail(absentPaths::words({path}));
		named.push_back(fileTree::located(path));
		if(fileTree::isFolder(path)) found.folders.push_back(files::resolved(path).value_or(""));
		gather(path, found);
	}
	dropRepeats(found.files);
	found.walked.insert(found.files.begin(), found.files.end());
	for(const std::string& path : named) found.walked.erase(path);
	return found;
}

Strings snapshotStore::added(const savedSnapshot& snapshot) {
	namedPaths found;
	for(const std::string& folder : snapshot.folders) {
		if(files::isFolder(folder)) gather(folder, found);
	}
	dropRepeats(found.files);
	std::set<std::string> held;
	for(const snapshotFile& file : snapshot.files) held.insert(file.path);
	std::erase_if(found.files, [&](const std::string& path) { return held.contains(path); });
	std::sort(found.files.begin(), found.files.end());
	return found.files;
}

snapshotStore::saving snapshotStore::save(const namedPaths& found, const std::string& label) {
	requireWithinLimits(found.files);
	removeAbandoned(root());
	const double now = wallClock::preciseNow();
	saving outcome;
	savedSnapshot& snapshot = outcome.snapshot;
	snapshot.created = static_cast<long long>(now);
	snapshot.microsecond = static_cast<long long>((now - static_cast<double>(snapshot.created)) * 1e6);
	snapshot.id = wallClock::format("Ymd-His", snapshot.created, "UTC") + "-" + hash::randomHex(2);
	snapshot.label = label;
	snapshot.folders = found.folders;
	snapshot.folder = root() + "/" + snapshot.id;
	const std::optional<ftError> error = failureOf([&]() { fill(outcome, found); });
	if(!error) return outcome;
	// Without a manifest nothing would list what was copied so far, nor drop it.
	fileTree::removeTree(snapshot.folder);
	fail(error->message, error->exitCode);
}

void snapshotStore::fill(saving& outcome, const namedPaths& found) {
	savedSnapshot& snapshot = outcome.snapshot;
	const std::string blobs = snapshot.folder + BLOBS;
	if(!files::makeFolder(blobs, 0700, true)) fail("cannot create " + snapshot.folder + ": " + files::lastProblem());
	for(const std::string& path : found.files) {
		const std::optional<ftError> error = failureOf([&]() { snapshot.files.push_back(keep(path, blobs)); });
		if(!error) continue;
		// A program at work in the folder, an ft edit among them, has files there that last a moment.
		if(!found.walked.contains(path) || fileTree::occupied(path)) fail(error->message, error->exitCode);
		outcome.vanished.push_back(path);
	}
	if(snapshot.files.empty()) fail("every file the paths name was gone before it could be copied");
	if(!outcome.vanished.empty()) files::removeFile(blobs + INCOMING);
	snapshot.folderModes = modesAbove(snapshot.files);
	const std::optional<std::string> json = manifestOf(snapshot).encoded(Json::PRETTY);
	if(!json) fail("cannot write the manifest in " + snapshot.folder + ": a file name or the label is not UTF-8");
	// Whole or not at all: a save that ends before this leaves no manifest, by which a later one knows to remove it.
	atomicFile::write(snapshot.folder + "/" + MANIFEST, *json + "\n", 0600);
}
