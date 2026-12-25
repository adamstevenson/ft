#include "renamesAcross.h"

#include "decodedFile.h"
#include "files.h"
#include "regex.h"
#include "shownPath.h"
#include "skippedFolders.h"
#include "treeWalk.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <optional>
#include <set>

namespace {
	// Each name costs a pass over every file.
	constexpr std::size_t MOST_NAMES = 8;
	constexpr std::size_t MOST_LOOKED_FOR = 4;
	constexpr std::size_t SHOWN_LINES = 5;
	constexpr std::size_t SHOWN_FILES = 8;
	// Up to so many lines are quoted. Measured: told the numbers alone, Sonnet 5 took every line of a file for the name
	// it was to keep, where one of them held the renamed one too.
	constexpr std::size_t MOST_QUOTED = 12;
	constexpr std::size_t QUOTE_CLIP = 120;
	// What a look through a project may take; past that it is given up.
	constexpr long long MOST_FILES = 5000;
	constexpr long long MOST_BYTES = 67108864;
	constexpr double MOST_SECONDS = 0.5;

	// load_all, loadAll.
	const std::string COMPOUND = "~[A-Za-z0-9]_[A-Za-z0-9]|[a-z0-9][A-Z]~";

	struct holder {
		std::string path;
		std::vector<leftNames::namedLine> lines;
	};

	std::string shownLines(const Strings& lines) {
		std::string word = "line ";
		if(lines.size() > 1) word = "lines ";
		if(lines.size() <= SHOWN_LINES) return word + briefList::joined(lines);
		const Strings first(lines.begin(), lines.begin() + SHOWN_LINES);
		return word + text::join(", ", first) + " and " + std::to_string(lines.size() - SHOWN_LINES) + " more";
	}

	std::string shownPaths(const Strings& paths) {
		if(paths.size() > 2) return std::to_string(paths.size()) + " other files";
		Strings shown;
		for(const std::string& path : paths) shown.push_back(shownPath::of(path));
		return briefList::joined(shown);
	}

	// The deepest folder all of these files are in. A path without one, as a.txt is, is looked at whole, since the folder
	// above "." is "." again.
	std::string commonFolder(const Strings& paths) {
		Strings whole = paths;
		if(std::ranges::any_of(paths, [](const std::string& path) { return files::folderOf(path) == "."; })) {
			for(std::string& path : whole) path = files::resolved(path).value_or("/");
		}
		std::string folder = files::folderOf(whole[0]);
		const auto isBelow = [&](const std::string& path) { return files::isInside(path, folder); };
		while(folder != files::folderOf(folder) && !std::ranges::all_of(whole, isBelow)) folder = files::folderOf(folder);
		return folder;
	}

	// The text files below a folder that have one of some names, less those left out.
	class nameSearch {
	public:
		nameSearch(const Strings& names, const std::set<std::string>& leftOut)
			: names(names), leftOut(leftOut), walk(skippedFolders::NOT_OWN_CODE), found(names.size()),
				until(wallClock::preciseNow() + MOST_SECONDS) {}

		// By the place of the name; nothing when there is too much to look through.
		std::optional<std::vector<std::vector<holder>>> below(const std::string& folder) {
			walk.entries(folder, [&](const walkedEntry& entry) { if(entry.isFile()) look(entry); });
			if(isGivenUp) return std::nullopt;
			return found;
		}

	private:
		const Strings& names;
		const std::set<std::string>& leftOut;
		treeWalk walk;
		std::vector<std::vector<holder>> found;
		double until;
		long long fileCount = 0;
		long long byteCount = 0;
		bool isGivenUp = false;

		void look(const walkedEntry& entry) {
			const std::string head = decodedFile::headOfRegular(entry.path());
			if(decodedFile::looksBinary(head)) return;
			fileCount++;
			byteCount += static_cast<long long>(entry.status().st_size);
			if(fileCount > MOST_FILES || byteCount > MOST_BYTES || wallClock::preciseNow() > until) {
				isGivenUp = true;
				walk.stop();
				return;
			}
			if(decodedFile::isWhole(head)) {
				lookIn(entry.path(), head);
			} else {
				lookIn(entry.path(), files::read(entry.path()).value_or(""));
			}
		}

		void lookIn(const std::string& path, const std::string& content) {
			const std::size_t count = names.size();
			for(std::size_t index = 0; index < count; index++) {
				if(!text::contains(content, names[index])) continue;
				if(leftOut.contains(files::resolved(path).value_or(path))) return;
				const std::vector<leftNames::namedLine> lines = leftNames::linesWith(names[index], content);
				if(!lines.empty()) found[index].push_back({path, lines});
			}
		}
	};

	// src/a.php:20 `$rates->load($name)`, a line each.
	std::string quotedLines(const std::vector<holder>& holders) {
		Strings quoted;
		for(const auto& [path, lines] : holders) {
			for(const auto& [number, text] : lines) {
				quoted.push_back(shownPath::of(path) + ":" + number + " `" + utf8Text::clipped(text, QUOTE_CLIP) + "`");
			}
		}
		return text::join(", ", quoted);
	}

	std::string holderWords(const std::vector<holder>& holders) {
		std::size_t lineCount = 0;
		for(const holder& each : holders) lineCount += each.lines.size();
		if(lineCount <= MOST_QUOTED) return quotedLines(holders);
		Strings shown;
		for(const auto& [path, lines] : holders) {
			if(shown.size() == SHOWN_FILES) break;
			Strings numbers;
			for(const leftNames::namedLine& line : lines) numbers.push_back(line.number);
			shown.push_back(shownPath::of(path) + " (" + shownLines(numbers) + ")");
		}
		std::string words = text::join(", ", shown);
		if(holders.size() > SHOWN_FILES) {
			words += " and " + quantity::of(holders.size() - SHOWN_FILES, "more file", "more files");
		}
		return words;
	}
}

std::string renamesAcross::leftover::words(const Strings& written) const {
	Strings renamers;
	for(const std::string& path : renamedIn) {
		if(text::isOneOf(path, written)) renamers.push_back(path);
	}
	if(lines.empty() || renamers.empty()) return "";
	// Renamed in one other file, a plain word is most likely another name here, and so is one on many lines.
	if(renamers.size() == 1 && (lines.size() > SHOWN_LINES || !regex::matches(COMPOUND, name))) return "";
	return name + ", which this batch renames to " + newName + " in " + shownPaths(renamers) + ", still stands here on "
		+ shownLines(lines) + "; if the task means every one, that is still to do";
}

std::vector<renamesAcross::leftover> renamesAcross::leftIn(const std::string& path, const std::string& original,
	const std::string& updated) const {
	const auto own = std::ranges::find_if(files, [&](const auto& file) { return file.first == path; });
	std::vector<leftover> left;
	const auto isRenamedHere = [&](const std::string& name) {
		return own != files.end() && (own->second.all().has(name) || own->second.putsIn(name));
	};
	for(const auto& [other, names] : files) {
		if(other == path) continue;
		for(const auto& [before, after] : names.all()) {
			if(isRenamedHere(before) || names.putsIn(before)) continue;
			const auto known = std::ranges::find_if(left, [&](const leftover& each) { return each.name == before; });
			if(known != left.end()) {
				if(known->newName == after.name) known->renamedIn.push_back(other);
				continue;
			}
			if(left.size() == MOST_NAMES) return left;
			left.push_back({before, after.name, {other}, leftNames::linesKeeping(before, original, updated)});
		}
	}
	return left;
}

Strings renamesAcross::elsewhere(const Strings& written) const {
	const std::vector<std::pair<std::string, std::string>> shared = sharedBy(written);
	if(shared.empty()) return {};
	Strings names;
	for(const auto& [before, after] : shared) names.push_back(before);
	std::set<std::string> batched;
	for(const auto& [path, renamed] : files) batched.insert(files::resolved(path).value_or(path));
	const std::string& base = shownPath::base();
	std::optional<std::vector<std::vector<holder>>> found;
	std::string folder = base;
	const auto isBelowBase = [&](const std::string& path) { return files::isInside(path, base); };
	if(!base.empty() && std::ranges::all_of(written, isBelowBase)) found = nameSearch(names, batched).below(base);
	if(!found) {
		folder = commonFolder(written);
		if(folder != base) found = nameSearch(names, batched).below(folder);
	}
	Strings words;
	if(!found) return words;
	std::string where = "files";
	if(folder != base) where += " under " + shownPath::of(folder);
	const std::size_t count = shared.size();
	for(std::size_t index = 0; index < count; index++) {
		if((*found)[index].empty()) continue;
		words.push_back("this batch puts " + shared[index].second + " in place of " + shared[index].first
			+ " in several files, and " + shared[index].first + " also stands in " + where + " it does not write: "
			+ holderWords((*found)[index]) + "; look at each line for the renamed one");
	}
	return words;
}

std::vector<std::pair<std::string, std::string>> renamesAcross::sharedBy(const Strings& written) const {
	std::vector<std::pair<std::string, std::string>> once;
	std::vector<std::pair<std::string, std::string>> shared;
	const auto isNew = [&](const auto& renamed) { return std::ranges::find(shared, renamed) == shared.end(); };
	for(const auto& [path, names] : files) {
		if(!text::isOneOf(path, written)) continue;
		for(const auto& [before, after] : names.all()) {
			const std::pair<std::string, std::string> renamed(before, after.name);
			if(std::ranges::find(once, renamed) == once.end()) {
				once.push_back(renamed);
			} else if(shared.size() < MOST_LOOKED_FOR && isNew(renamed) && !isTraded(before)) {
				shared.push_back(renamed);
			}
		}
	}
	return shared;
}

// Whether some edit puts the old name in where it was not.
bool renamesAcross::isTraded(const std::string& name) const {
	return std::ranges::any_of(files, [&](const auto& file) { return file.second.putsIn(name); });
}
