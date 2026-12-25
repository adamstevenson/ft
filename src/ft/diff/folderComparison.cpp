#include "folderComparison.h"

#include "byteStream.h"
#include "decodedFile.h"
#include "descent.h"
#include "fail.h"
#include "fileAttributes.h"
#include "fileComparison.h"
#include "files.h"
#include "fileTree.h"
#include "ftReport.h"
#include "pathKind.h"
#include "shownPath.h"
#include "unreadableFolder.h"
#include "wording.h"

#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <span>
#include <unordered_map>

namespace {
	// Differing files given line counts, and entries listed of each kind.
	constexpr std::size_t SHOWN = 50;
	constexpr std::size_t COMPARED_AT_ONCE = 64 * 1024;
	const std::string GIT_WORDS = ".git was not compared";

	// A path only one side has => its file count.
	using groupedEntries = orderedMap<std::string, long long>;

	// Everything under a folder but .git, each entry by its path from there with what lstat() says of it.
	struct folderEntries {
		std::map<std::string, struct stat> statuses;
		// The folders that cannot be read, each with a / at its end.
		Strings closed;
		bool holdsGit = false;

		explicit folderEntries(const std::string& root) {
			way.enter("", fileTree::entries(root));
			while(way.next()) take(root, way.folder() + way.entry());
		}

		bool isClosed(const std::string& relative) const { return text::isOneOf(relative, closed); }
		// Whether an entry lies in a closed folder, so that nobody can say if it is there.
		bool hides(const std::string& relative) const {
			return std::any_of(closed.begin(), closed.end(),
				[&](const std::string& folder) { return text::startsWith(relative, folder); });
		}

	private:
		// Each folder by its path from the root, with a / at its end.
		descent<std::string, std::string> way;

		void take(const std::string& root, const std::string& relative) {
			const std::string path = root + "/" + relative;
			const std::optional<struct stat> status = files::linkStatus(path);
			if(!status) fail("cannot read " + shownPath::of(path) + ": " + files::lastProblem());
			const bool isFolder = pathKind::isFolder(*status);
			if(way.entry() == ".git" && isFolder) {
				holdsGit = true;
				return;
			}
			statuses[relative] = *status;
			if(!isFolder) return;
			std::optional<Strings> inside = files::names(path);
			if(inside && unreadableFolder::canEnter(path)) {
				way.enter(relative + "/", std::move(*inside));
			} else {
				closed.push_back(relative + "/");
			}
		}
	};

	// What one side has and the other lacks, each folder with the files it holds at any depth: a folder of 300 files is
	// one entry, the highest one the other side has no folder for. A folder comes before what it holds, so its entry is
	// known by then.
	groupedEntries onlyIn(const folderEntries& side, const folderEntries& other) {
		groupedEntries only;
		std::unordered_map<std::string, std::string> entryOfFolder;
		for(const auto& [relative, status] : side.statuses) {
			const bool isFolder = pathKind::isFolder(status);
			std::string entry = relative;
			if(isFolder) entry += "/";
			const auto around = entryOfFolder.find(files::folderOf(relative));
			if(around != entryOfFolder.end()) entry = around->second;
			const auto there = other.statuses.find(relative);
			const bool isThere = there != other.statuses.end();
			if(isFolder && !(isThere && pathKind::isFolder(there->second))) entryOfFolder[relative] = entry;
			if(isThere || other.hides(relative)) continue;
			only[entry] += static_cast<long long>(!isFolder);
		}
		return only;
	}

	// Of two files that can be read.
	bool hasSameBytes(const std::string& left, const std::string& right) {
		if(files::size(left) != files::size(right)) return false;
		const std::unique_ptr<byteStream> leftStream = byteStream::ofFile(left);
		const std::unique_ptr<byteStream> rightStream = byteStream::ofFile(right);
		if(!leftStream || !rightStream) return false;
		while(true) {
			const std::string bytes = leftStream->read(COMPARED_AT_ONCE);
			if(bytes != rightStream->read(COMPARED_AT_ONCE)) return false;
			if(bytes.empty()) return leftStream->isSound() && rightStream->isSound();
		}
	}

	// Read by readlink, never followed: "-> a.txt, now -> b.txt".
	std::string linkShift(const std::string& left, const std::string& right) {
		return "-> " + files::linkTarget(left).value_or("") + ", now -> " + files::linkTarget(right).value_or("");
	}

	class comparison {
	public:
		comparison(const std::string& left, const std::string& right)
			: left(left), right(right), leftEntries(left), rightEntries(right),
			onlyLeft(onlyIn(leftEntries, rightEntries)), onlyRight(onlyIn(rightEntries, leftEntries)) {
			unread.insert(leftEntries.closed.begin(), leftEntries.closed.end());
			unread.insert(rightEntries.closed.begin(), rightEntries.closed.end());
			for(const auto& [relative, status] : leftEntries.statuses) {
				const auto other = rightEntries.statuses.find(relative);
				if(other != rightEntries.statuses.end()) weigh(relative, status, other->second);
			}
		}

		int emit() const {
			const std::string names = labelOf(left) + " and " + labelOf(right);
			const bool isSame = onlyLeft.empty() && onlyRight.empty() && differing.empty() && modes.empty()
				&& links.empty() && types.empty() && unread.empty();
			const bool skipsGit = leftEntries.holdsGit || rightEntries.holdsGit;
			std::string skipped;
			if(skipsGit) skipped = "; " + GIT_WORDS;
			if(isSame) {
				return ftReport::noResult(names + " are identical: " + quantity::of(identical, "file", "files") + skipped);
			}
			ftReport::verdict(names + ": " + text::join(", ", counts()));
			emitDiffering();
			emitChanged("could not be read", Strings(unread.begin(), unread.end()),
				[&](const std::string& relative) { return unreadWords(relative); });
			emitChanged("mode changed", modes,
				[&](const std::string& relative) { return modeShift(relative); });
			emitChanged("link retargeted", links,
				[&](const std::string& relative) { return linkShift(inLeft(relative), inRight(relative)); });
			emitChanged("type changed", types, [&](const std::string& relative) {
				return pathKind::word(leftEntries.statuses.at(relative)) + " → "
					+ pathKind::word(rightEntries.statuses.at(relative));
			});
			emitOnly("only in left", onlyLeft, left);
			emitOnly("only in right", onlyRight, right);
			if(skipsGit) ftReport::note(GIT_WORDS);
			if(!unread.empty()) return FT_ERROR;
			return FT_OK;
		}

	private:
		std::string left;
		std::string right;
		folderEntries leftEntries;
		folderEntries rightEntries;
		groupedEntries onlyLeft;
		groupedEntries onlyRight;
		Strings differing;
		// Files of both sides and closed folders of either.
		std::set<std::string> unread;
		Strings modes;
		Strings links;
		Strings types;
		long long identical = 0;

		std::string inLeft(const std::string& relative) const { return left + "/" + relative; }
		std::string inRight(const std::string& relative) const { return right + "/" + relative; }

		static std::string labelOf(const std::string& folder) {
			return text::trimRight(shownPath::of(folder), "/") + "/";
		}

		// "rw-r--r-- 644 → rwxr-xr-x 755"
		std::string modeShift(const std::string& relative) const {
			return fileAttributes::permissions(pathKind::modeOf(leftEntries.statuses.at(relative))) + " → "
				+ fileAttributes::permissions(pathKind::modeOf(rightEntries.statuses.at(relative)));
		}

		// "in left/", "in left/ and right/", with the sizes and modes of two files where they differ.
		std::string unreadWords(const std::string& relative) const {
			const bool isFolder = text::endsWith(relative, "/");
			Strings sides;
			if(isUnread(leftEntries, relative, inLeft(relative))) sides.push_back(labelOf(left));
			if(isUnread(rightEntries, relative, inRight(relative))) sides.push_back(labelOf(right));
			std::string words = "in " + text::join(" and ", sides);
			if(isFolder) return words;
			const struct stat& leftStatus = leftEntries.statuses.at(relative);
			const struct stat& rightStatus = rightEntries.statuses.at(relative);
			if(leftStatus.st_size != rightStatus.st_size) {
				words += "; " + byteSize::exact(leftStatus.st_size) + " vs " + byteSize::exact(rightStatus.st_size);
			}
			if(pathKind::modeOf(leftStatus) != pathKind::modeOf(rightStatus)) words += "; mode " + modeShift(relative);
			return words;
		}

		static bool isUnread(const folderEntries& side, const std::string& relative, const std::string& path) {
			if(text::endsWith(relative, "/")) return side.isClosed(relative);
			return !files::isReadable(path);
		}

		// A file whose bytes differ is listed as differing even when its mode changed too; its row says both.
		void weigh(const std::string& relative, const struct stat& leftStatus, const struct stat& rightStatus) {
			const std::string leftPath = inLeft(relative);
			const std::string rightPath = inRight(relative);
			const bool isLink = pathKind::isLink(leftStatus);
			if((leftStatus.st_mode & S_IFMT) != (rightStatus.st_mode & S_IFMT)) {
				types.push_back(relative);
			} else if(isLink && files::linkTarget(leftPath) != files::linkTarget(rightPath)) {
				links.push_back(relative);
			} else if(pathKind::isFile(leftStatus) && !(files::isReadable(leftPath) && files::isReadable(rightPath))) {
				unread.insert(relative);
			} else if(pathKind::isFile(leftStatus) && !hasSameBytes(leftPath, rightPath)) {
				differing.push_back(relative);
			} else if(!isLink && pathKind::modeOf(leftStatus) != pathKind::modeOf(rightStatus)) {
				modes.push_back(relative);
			} else if(!pathKind::isFolder(leftStatus)) {
				identical++;
			}
		}

		Strings counts() const {
			Strings counted;
			if(!differing.empty()) {
				counted.push_back(quantity::of(differing.size(), "differs", "differ"));
			}
			if(!unread.empty()) counted.push_back(std::to_string(unread.size()) + " could not be read");
			if(!modes.empty()) counted.push_back(std::to_string(modes.size()) + " mode changed");
			if(!links.empty()) counted.push_back(std::to_string(links.size()) + " link retargeted");
			if(!types.empty()) counted.push_back(std::to_string(types.size()) + " type changed");
			if(!onlyLeft.empty()) counted.push_back(std::to_string(onlyLeft.size()) + " only in left");
			if(!onlyRight.empty()) counted.push_back(std::to_string(onlyRight.size()) + " only in right");
			counted.push_back(std::to_string(identical) + " identical");
			return counted;
		}

		static void openSection(const std::string& heading, std::size_t count) {
			ftReport::label(heading + " (" + std::to_string(count) + ")\n");
		}

		static void noteMore(const std::string& heading, std::size_t count) {
			if(count > SHOWN) ftReport::note(std::to_string(count - SHOWN) + " more " + heading);
		}

		static std::span<const std::string> firstOf(const Strings& relatives) {
			return std::span(relatives).first(std::min(relatives.size(), SHOWN));
		}

		// Shown: each path with its added and removed lines. Data: path, differs, added, removed, the counts - when a
		// side is binary.
		void emitDiffering() const {
			if(differing.empty()) return;
			openSection("differ", differing.size());
			for(const std::string& relative : firstOf(differing)) {
				const std::string leftPath = inLeft(relative);
				const std::string rightPath = inRight(relative);
				std::string counted = "-\t-";
				std::string shown;
				if(isBinary(leftPath) || isBinary(rightPath)) {
					shown = "binary, " + byteSize::exact(files::size(leftPath)) + " vs " + byteSize::exact(files::size(rightPath));
				} else {
					const fileComparison::lineCounts changed = fileComparison::changedLines(leftPath, rightPath);
					shown = "+" + std::to_string(changed.added) + " −" + std::to_string(changed.removed);
					counted = std::to_string(changed.added) + "\t" + std::to_string(changed.removed);
				}
				const bool hasOtherMode = pathKind::modeOf(leftEntries.statuses.at(relative))
					!= pathKind::modeOf(rightEntries.statuses.at(relative));
				if(hasOtherMode) shown += "; mode " + modeShift(relative);
				const std::string name = shownPath::onOneLine(relative);
				ftReport::row("  " + text::padRight(name, 40) + " " + shown + "\n",
					name + "\tdiffers\t" + counted + "\n");
				ftReport::file(leftPath);
				ftReport::file(rightPath);
			}
			noteMore("differ", differing.size());
		}

		static bool isBinary(const std::string& path) {
			return decodedFile::looksBinary(files::readPart(path, 0, decodedFile::SNIFF_BYTES).value_or(""));
		}

		// One section of changed entries, each shown with what describe says of it.
		static void emitChanged(const std::string& heading, const Strings& relatives,
			const std::function<std::string(const std::string&)>& describe) {
			if(relatives.empty()) return;
			openSection(heading, relatives.size());
			for(const std::string& relative : firstOf(relatives)) {
				const std::string name = shownPath::onOneLine(relative);
				ftReport::row("  " + text::padRight(name, 40) + " " + shownPath::onOneLine(describe(relative)) + "\n",
					name + "\t" + heading + "\t-\t-\n");
			}
			noteMore(heading, relatives.size());
		}

		static void emitOnly(const std::string& heading, const groupedEntries& groups, const std::string& root) {
			if(groups.empty()) return;
			openSection(heading, groups.size());
			std::size_t room = SHOWN;
			for(const auto& [entry, fileCount] : groups) {
				if(room == 0) break;
				room--;
				const std::string name = shownPath::onOneLine(entry);
				std::string shown = "  " + name;
				if(text::endsWith(entry, "/")) shown += " (" + quantity::of(fileCount, "file", "files") + ")";
				ftReport::row(shown + "\n", name + "\t" + heading + "\t-\t-\n");
				if(files::isFile(root + "/" + entry)) ftReport::file(root + "/" + entry);
			}
			noteMore(heading, groups.size());
		}
	};
}

int folderComparison::emit(const std::string& left, const std::string& right) {
	return comparison(left, right).emit();
}
