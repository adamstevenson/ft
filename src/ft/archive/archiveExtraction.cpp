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
#include "replacementFile.h"
#include "shownPath.h"
#include "standingEntries.h"
#include "wording.h"

#include <algorithm>
#include <unordered_map>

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
			findReplacements(found);
			findPlaces();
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
			const std::optional<ftError> stopped = failureOf([&]() { writeAll(); });
			if(stopped) {
				fail(stopped->message + "; stopped with " + tally.label() + " written into " + shownPath::of(to));
			}
			report(limit);
			return FT_OK;
		}

	private:
		std::string archive;
		std::string to;
		std::unique_ptr<archiveReader> reader;
		archiveEntries entries;
		standingEntries standing;
		// The index of a file entry => that of the entry at whose place its content is written: its own, or the first
		// hard link to it where a later entry has its name.
		std::unordered_map<std::size_t, std::size_t> places;
		transferTally tally;
		// The existing files the extraction would replace.
		orderedMap<std::string, bool> replaced;
		// Files and links written, path => bytes.
		orderedMap<std::string, long long> written;
		long long skipped = 0;
		// One for each file that has another owner than the one it replaced.
		Strings ownerNotes;
		Strings foldersWithoutMode;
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

		void writeAll() {
			extractionFolders folders(to);
			writeFolders(folders);
			reader->eachFileOf(entries,
				[&](std::size_t index, byteStream& content) { writeFile(folders, index, content); });
			writeLinks(folders);
			applyFolderAttributes(folders);
		}

		void writeFolders(extractionFolders& folders) {
			for(std::size_t index = 0; index < entries.size(); index++) {
				if(!isFolderToMake(index)) continue;
				folders.made(entries[index].name);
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
			keepNote(atomicFile::fromStream(target, content, modeFor(file)));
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
			replacementFile link(target.path);
			if(link.path().empty() || !link.installLink(entry.target)) {
				fail("cannot make the link " + shownPath::of(target.name) + ": " + files::lastProblem());
			}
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
			keepNote(atomicFile::copy(source, target, modeFor(entry)));
			keepTime(target, entry);
			const long long size = files::size(target.path);
			tally.countFile(size);
			written[target.name] = size;
		}

		// Last, so that a folder the archive marks read-only is still written into first and no write moves its time,
		// and deepest first, as a folder that may not be entered closes all below it.
		void applyFolderAttributes(extractionFolders& folders) {
			for(const std::size_t index : foldersDeepestFirst()) {
				const archiveEntry& entry = entries[index];
				const std::string path = folders.made(entry.name);
				if(!files::setMode(path, modeFor(entry))) foldersWithoutMode.push_back(destination(entry.name));
				keepTime({path, destination(entry.name)}, entry);
			}
		}

		// The indexes of those to make.
		std::vector<std::size_t> foldersDeepestFirst() const {
			std::vector<std::pair<std::ptrdiff_t, std::size_t>> byDepth;
			for(std::size_t index = 0; index < entries.size(); index++) {
				if(isFolderToMake(index)) byDepth.emplace_back(-std::ranges::count(entries[index].name, '/'), index);
			}
			std::ranges::sort(byDepth);
			std::vector<std::size_t> indexes;
			for(const auto& [depth, index] : byDepth) indexes.push_back(index);
			return indexes;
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
			if(more > 0) ftReport::note(std::to_string(more) + " more written; pass limit to list them");
			if(!ownerNotes.empty()) ftReport::note(briefList::of(ownerNotes));
			if(!withoutTime.empty()) ftReport::note("could not set the time of " + briefList::ofPaths(withoutTime));
			if(foldersWithoutMode.empty()) return;
			ftReport::note("could not set the mode of " + briefList::ofPaths(foldersWithoutMode));
		}
	};
}

int archiveExtraction::run(const std::string& archive, const std::string& to, bool isForced, long long limit) {
	if(to.empty()) fail("extract needs to: the folder to extract into");
	return extraction(archive, givenPath::tidy(to)).extract(isForced, limit);
}
