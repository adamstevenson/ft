#include "archiveExtraction.h"

#include "archiveKind.h"
#include "archiveSafety.h"
#include "atomicFile.h"
#include "extractionFolders.h"
#include "fail.h"
#include "files.h"
#include "fileTree.h"
#include "ftReport.h"
#include "givenPath.h"
#include "newFileMode.h"
#include "pathsOnDisk.h"
#include "shownPath.h"
#include "standingEntries.h"
#include "wording.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace {
	using kind = archiveEntry::kind;

	const std::string NOT_A_FOLDER = " (not a folder, where the archive has one)";

	mode_t modeFor(const archiveEntry& entry) {
		return newFileMode::extracted(static_cast<mode_t>(entry.mode));
	}

	class extraction {
	public:
		// Checks everything; nothing is written before extract().
		extraction(const std::string& archive, const std::string& to) : archive(archive), to(to),
			reader(readerFor(archive, to)), entries(reader->entries()), standing(entries) {
			for(const archiveEntry& entry : entries) fileTree::requireCreatableLength(destination(entry.name));
			pathsOnDisk found(to);
			refuseUnsafe(found);
			refuseEncrypted();
			findReplacements(found);
			findPlaces();
			findCopied();
		}

		int extract(bool isForced, long long limit) {
			if(entries.empty()) return ftReport::noResult(shownPath::of(archive) + " is empty; nothing was extracted");
			if(!replaced.empty() && !isForced) {
				fail("would replace " + replacedCount() + ", so nothing was extracted (pass force to replace them): "
					+ briefList::ofPaths(replaced.keys()));
			}
			if(!files::isFolder(to) && !files::makeFolder(to, 0777, true)) {
				fail("cannot create " + shownPath::of(to) + ": " + files::lastProblem());
			}
			if(isForced) whenOccupied = standingFile::replaced;
			const std::optional<ftError> stopped = failureOf([&]() { writeAll(); });
			if(stopped) {
				fail(stopped->message + "; stopped with " + tally.label() + " written into " + shownPath::of(to)
					+ replacedAlready() + unsetModes("; "));
			}
			report(limit);
			return FT_OK;
		}

	private:
		// A file and the mode it is to have in the end.
		struct lateMode {
			std::string name;
			mode_t mode;
		};

		std::string archive;
		std::string to;
		std::unique_ptr<archiveReader> reader;
		archiveEntries entries;
		standingEntries standing;
		// The index of a file entry => that of the entry at whose place its content is written: its own, or the first
		// hard link to it where a later entry has its name.
		std::unordered_map<std::size_t, std::size_t> places;
		// The indexes of the file entries that hard links are copied from.
		std::unordered_set<std::size_t> copiedFrom;
		// What becomes of a file that is there although the check found none.
		standingFile whenOccupied = standingFile::refused;
		transferTally tally;
		// The existing files the extraction would replace.
		orderedMap<std::string, bool> replaced;
		// Files and links written, path => bytes.
		orderedMap<std::string, long long> written;
		long long skipped = 0;
		// One for each file that has another owner than the one it replaced.
		Strings ownerNotes;
		std::vector<lateMode> lateModes;
		// The indexes of the folders made or found there so far.
		std::vector<std::size_t> foldersReached;
		Strings withoutMode;
		Strings withoutTime;

		static std::unique_ptr<archiveReader> readerFor(const std::string& archive, const std::string& to) {
			if(fileTree::occupied(to) && !files::isFolder(to)) fail(shownPath::of(to) + " is not a folder");
			return archiveKind::reader(archive);
		}

		std::string destination(const std::string& name) const { return to + "/" + name; }

		std::string replacedCount() const {
			return quantity::of(replaced.size(), "existing file", "existing files");
		}

		void refuseUnsafe(pathsOnDisk& found) const {
			const archiveSafety safety(entries);
			Strings refused;
			for(const archiveEntry& entry : entries) {
				const std::string reason = unsafeReason(entry, safety, found);
				if(!reason.empty()) refused.push_back(shownPath::onOneLine(entry.name + " (" + reason + ")"));
			}
			if(refused.empty()) return;
			fail("refused " + quantity::of(refused.size(), "unsafe entry", "unsafe entries")
				+ ", so nothing was extracted: " + briefList::of(refused));
		}

		void refuseEncrypted() const {
			Strings encrypted;
			for(const archiveEntry& entry : entries) {
				if(entry.type == kind::file && entry.isEncrypted) encrypted.push_back(shownPath::onOneLine(entry.name));
			}
			if(encrypted.empty()) return;
			fail(shownPath::of(archive) + " holds " + quantity::of(encrypted.size(), "encrypted file", "encrypted files")
				+ ", which ft cannot decrypt, so nothing was extracted: " + briefList::of(encrypted));
		}

		// archiveSafety's reasons, which list marks too, then a path or a target through a link already on disk.
		std::string unsafeReason(const archiveEntry& entry, const archiveSafety& safety, pathsOnDisk& found) const {
			const std::string reason = safety.reason(entry, "outside " + shownPath::of(to));
			if(!reason.empty()) return reason;
			const std::string above = found.linkAbove(entry.name);
			if(!above.empty()) return "inside " + shownPath::of(destination(above)) + ", a link already there";
			std::string words = "a link to ";
			std::string passed;
			if(entry.type == kind::link) {
				pathsOnDisk::trail trail(found);
				passed = archivePath::linkOnTheWay(entry.name, entry.target, trail);
			} else if(entry.type == kind::hardlink) {
				words = "a hard link to ";
				passed = found.linkAbove(entry.linkedName());
			}
			if(passed.empty()) return "";
			return words + entry.target + ", through " + shownPath::of(destination(passed)) + ", a link already there";
		}

		// A file over a folder, or a folder over a file (or a link), is never written, forced or not.
		void findReplacements(pathsOnDisk& found) {
			orderedMap<std::string, bool> blocked;
			for(std::size_t index = 0; index < entries.size(); index++) {
				const archiveEntry& entry = entries[index];
				if(standing.isReplaced(index) || entry.name.empty() || entry.type == kind::special) continue;
				const std::string above = found.otherThanFolderAbove(entry.name);
				if(!above.empty()) blocked[shownPath::of(destination(above)) + NOT_A_FOLDER] = true;
				const pathsOnDisk::kind occupant = found.kindOf(entry.name);
				if(occupant == pathsOnDisk::kind::missing) continue;
				const std::string path = destination(entry.name);
				const bool wantsFolder = entry.type == kind::folder;
				const bool isFolder = occupant == pathsOnDisk::kind::folder;
				if(wantsFolder && !isFolder) blocked[shownPath::of(path) + NOT_A_FOLDER] = true;
				if(!wantsFolder && isFolder) {
					blocked[shownPath::of(path) + " (a folder, where the archive has a file)"] = true;
				}
				if(!wantsFolder && !isFolder) replaced[path] = true;
			}
			if(blocked.empty()) return;
			fail("cannot extract over " + briefList::of(blocked.keys()) + "; nothing was extracted");
		}

		void findPlaces() {
			for(std::size_t index = 0; index < entries.size(); index++) {
				const std::optional<std::size_t> content = standing.contentOf(index);
				if(standing.isReplaced(index) || !content) continue;
				if(*content == index || standing.isReplaced(*content)) places.try_emplace(*content, index);
			}
		}

		// Once every place is known, as an archive may hold a hard link before its file.
		void findCopied() {
			for(std::size_t index = 0; index < entries.size(); index++) {
				const std::optional<std::size_t> content = standing.contentOf(index);
				if(standing.isReplaced(index) || !content) continue;
				if(places.at(*content) != index) copiedFrom.insert(*content);
			}
		}

		// What is written gets its modes when the writing fails as well, and the first problem is the one told.
		void writeAll() {
			extractionFolders folders(to, modesAtWork());
			std::optional<ftError> problem = failureOf([&]() { writeEntries(folders); });
			const std::optional<ftError> lateProblem = applyLateAttributes(folders);
			if(!problem) problem = lateProblem;
			if(problem) fail(problem->message, problem->exitCode);
		}

		void writeEntries(extractionFolders& folders) {
			writeFolders(folders);
			reader->eachFileOf(entries,
				[&](std::size_t index, byteStream& content) { writeFile(folders, index, content); });
			writeLinks(folders);
		}

		// Until everything is written a folder is closed to all it will be closed to, except to its owner.
		extractionFolders::folderModes modesAtWork() const {
			extractionFolders::folderModes modes;
			for(std::size_t index = 0; index < entries.size(); index++) {
				if(isFolderToMake(index)) modes[entries[index].name] = modeFor(entries[index]) | S_IRWXU;
			}
			return modes;
		}

		void writeFolders(extractionFolders& folders) {
			for(std::size_t index = 0; index < entries.size(); index++) {
				if(!isFolderToMake(index)) continue;
				folders.made(entries[index].name);
				foldersReached.push_back(index);
				tally.countFolder();
			}
		}

		bool isFolderToMake(std::size_t index) const {
			return entries[index].type == kind::folder && !entries[index].name.empty() && !standing.isReplaced(index);
		}

		filePlace placeOf(extractionFolders& folders, const std::string& name) const {
			return {folders.placeOf(name), destination(name)};
		}

		void writeFile(extractionFolders& folders, std::size_t index, byteStream& content) {
			const auto place = places.find(index);
			if(place == places.end() || entries[place->second].name.empty()) return;
			const archiveEntry& file = entries[index];
			const filePlace target = placeOf(folders, entries[place->second].name);
			const mode_t mode = modeFor(file);
			mode_t firstMode = mode;
			if(copiedFrom.contains(index)) firstMode |= S_IRUSR;
			keepNote(atomicFile::fromStream(target, content, firstMode, whenOccupied));
			if(firstMode != mode) lateModes.push_back({entries[place->second].name, mode});
			keepTime(target, file);
			tally.countFile(file.size);
			written[target.name] = file.size;
		}

		// What was written stands without its time, too, on a filesystem that keeps none.
		void keepTime(const filePlace& target, const archiveEntry& entry) {
			if(entry.mtime > 0 && !files::setTimes(target.path, entry.mtime)) withoutTime.push_back(target.name);
		}

		void keepNote(const std::string& ownerNote) {
			if(!ownerNote.empty()) ownerNotes.push_back(ownerNote);
		}

		void writeLinks(extractionFolders& folders) {
			// Of their own, as the ones above go on from the file a hard link is a copy of.
			extractionFolders sources(to);
			for(std::size_t index = 0; index < entries.size(); index++) {
				if(standing.isReplaced(index)) continue;
				if(entries[index].type == kind::link) writeLink(folders, entries[index]);
				if(entries[index].type == kind::hardlink) writeHardLink(folders, sources, index);
				if(entries[index].type == kind::special) skipped++;
			}
		}

		void writeLink(extractionFolders& folders, const archiveEntry& entry) {
			const filePlace target = placeOf(folders, entry.name);
			atomicFile::link(entry.target, target, whenOccupied);
			tally.countLink();
			written[target.name] = 0;
		}

		// A hard link is written as a copy of the file it names, which is extracted by now, or was there before.
		void writeHardLink(extractionFolders& folders, extractionFolders& sources, std::size_t index) {
			const archiveEntry& entry = entries[index];
			std::string linkedName = entry.linkedName();
			if(const std::optional<std::size_t> content = standing.contentOf(index)) {
				const std::size_t place = places.at(*content);
				if(place == index) return;
				linkedName = entries[place].name;
			}
			const std::string source = sources.standing(linkedName);
			if(!files::isFile(source) || files::isLink(source)) {
				skipped++;
				return;
			}
			const filePlace target = placeOf(folders, entry.name);
			keepNote(atomicFile::copy(source, target, modeFor(entry), whenOccupied));
			keepTime(target, entry);
			const long long size = files::size(target.path);
			tally.countFile(size);
			written[target.name] = size;
		}

		// Last, so that a folder the archive marks read-only is still written into first and no write moves its time,
		// and deepest first, as a folder that may not be entered closes all below it. One that cannot be reached keeps no
		// other from its attributes; answers the first problem.
		std::optional<ftError> applyLateAttributes(extractionFolders& folders) {
			std::optional<ftError> first;
			for(const lateMode& late : lateModes) {
				const std::optional<ftError> problem = failureOf([&]() { applyFileMode(folders, late); });
				if(!first) first = problem;
			}
			for(const std::size_t index : foldersDeepestFirst()) {
				const std::optional<ftError> problem = failureOf([&]() { applyFolderAttributes(folders, entries[index]); });
				if(!first) first = problem;
			}
			return first;
		}

		void applyFileMode(extractionFolders& folders, const lateMode& late) {
			const std::string path = folders.standing(late.name);
			if(files::isLink(path) || !files::setMode(path, late.mode)) withoutMode.push_back(destination(late.name));
		}

		void applyFolderAttributes(extractionFolders& folders, const archiveEntry& entry) {
			const filePlace target(folders.entered(entry.name), destination(entry.name));
			if(!files::setMode(target.path, modeFor(entry))) withoutMode.push_back(target.name);
			keepTime(target, entry);
		}

		// The indexes of those reached.
		std::vector<std::size_t> foldersDeepestFirst() const {
			std::vector<std::pair<std::ptrdiff_t, std::size_t>> byDepth;
			for(const std::size_t index : foldersReached) {
				byDepth.emplace_back(-std::ranges::count(entries[index].name, '/'), index);
			}
			std::ranges::sort(byDepth);
			std::vector<std::size_t> indexes;
			for(const auto& [depth, index] : byDepth) indexes.push_back(index);
			return indexes;
		}

		// Of the existing files the extraction was allowed to replace, those that are gone.
		std::string replacedAlready() const {
			Strings gone;
			for(const std::string& path : replaced.keys()) {
				if(written.has(path)) gone.push_back(path);
			}
			if(gone.empty()) return "";
			return "; " + quantity::of(gone.size(), "existing file is", "existing files are") + " replaced already: "
				+ briefList::ofPaths(gone);
		}

		std::string unsetModes(const std::string& before) const {
			if(withoutMode.empty()) return "";
			return before + "could not set the mode of " + briefList::ofPaths(withoutMode);
		}

		void report(long long limit) const {
			std::string text = "extracted " + shownPath::of(archive) + " into " + shownPath::of(to) + ": "
				+ tally.label();
			if(!replaced.empty()) text += "; replaced " + replacedCount();
			if(skipped > 0) {
				text += "; skipped " + quantity::of(skipped, "entry", "entries")
					+ " (devices, fifos, hard links to nothing)";
			}
			ftReport::verdict(text + "; done, the files below are in place");
			long long room = limit;
			for(const auto& [path, size] : written) {
				if(room == 0) break;
				room--;
				const std::string bytes = std::to_string(size) + "\n";
				ftReport::row("  " + shownPath::onOneLine(files::below(to, path)) + "  " + bytes,
					shownPath::whole(path) + "\t" + bytes);
				ftReport::file(path);
			}
			const long long more = static_cast<long long>(written.size()) - limit;
			if(more > 0) {
				ftReport::note(std::to_string(more) + " more written; action=\"list\" with limit="
					+ std::to_string(entries.size()) + " shows every name");
			}
			if(!ownerNotes.empty()) ftReport::note(briefList::of(ownerNotes));
			if(!withoutTime.empty()) ftReport::note("could not set the time of " + briefList::ofPaths(withoutTime));
			if(!withoutMode.empty()) ftReport::note(unsetModes(""));
		}
	};
}

int archiveExtraction::run(const std::string& archive, const std::string& to, bool isForced, long long limit) {
	if(to.empty()) fail("extract needs to: the folder to extract into");
	return extraction(archive, givenPath::tidy(to)).extract(isForced, limit);
}
