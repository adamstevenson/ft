#include "matchesElsewhere.h"

#include "descent.h"
#include "excludeList.h"
#include "files.h"
#include "givenPath.h"
#include "lineFilter.h"
#include "lineScan.h"
#include "nameGlobList.h"
#include "parallelWork.h"
#include "searchedArea.h"
#include "shownPath.h"
#include "skippedFolders.h"
#include "smallText.h"
#include "treeWalk.h"
#include "wording.h"

#include <algorithm>
#include <numeric>
#include <set>

namespace {
	// A look outside the search reads at most this many files.
	constexpr std::size_t MOST_FILES = 2000;
	constexpr std::size_t SHOWN_FOLDERS = 5;
	// Up to this many matches are named by file and line; more are counted.
	constexpr std::size_t SHOWN_LOCATIONS = 6;
	constexpr std::size_t SHOWN_LINES = 12;
	constexpr std::size_t LINE_WIDTH = 160;

	// "1 more matching line", or "1 matching line" when the search itself found none.
	std::string linesFound(long long count, long long insideMatches) {
		if(insideMatches > 0) return quantity::of(count, "more matching line", "more matching lines");
		return quantity::of(count, "matching line", "matching lines");
	}

	std::string uncounted(long long insideMatches) {
		if(insideMatches > 0) return ", not counted here";
		return "";
	}

	std::string globOf(const std::string& path) {
		const std::string extension = files::extensionOf(path);
		if(extension.empty()) return files::nameOf(path);
		return "*." + extension;
	}

	// The files with a match, in the order given.
	Strings filesMatching(const lineMatcher& matcher, const Strings& paths) {
		const std::size_t count = paths.size();
		// Not a vector of bool, whose neighbours two threads cannot set at once.
		std::vector<char> isMatching(count, 0);
		parallelWork::each(count, static_cast<long long>(count) * parallelWork::FILE_COST_BYTES, [&](std::size_t index) {
			if(matcher.matchesIn(smallText::of(paths[index]).value_or(""))) isMatching[index] = 1;
			return true;
		});
		Strings matching;
		for(std::size_t index = 0; index < count; index++) {
			if(isMatching[index] != 0) matching.push_back(paths[index]);
		}
		return matching;
	}

	// None for a folder that cannot be read.
	std::vector<files::entry> entriesOf(const std::string& folder) {
		return files::entries(folder).value_or(std::vector<files::entry>());
	}

	std::string realPath(const std::string& path) {
		return files::resolved(path).value_or("");
	}

	// The nearest folder above that holds a .git, or ''.
	std::string workTree(std::string folder) {
		while(!folder.empty() && folder != "/") {
			if(files::exists(folder + "/.git")) return folder;
			folder = files::folderOf(folder);
		}
		return "";
	}
}

std::string matchesLeftOut::words(const Strings& paths, const lineQuery& query, const nameGlobList& includes,
	long long insideMatches) {
	long long total = 0;
	Strings shown;
	// "*.tsx" for each kind of file that held a match, in name order.
	std::set<std::string> globs;
	for(const std::string& path : filesMatching(query.matcher, paths)) {
		query.matcher.each(smallText::of(path).value_or(""), [&](long long number, std::string_view line) {
			if(!query.filter.keeps(line)) return;
			total++;
			globs.insert(globOf(path));
			if(shown.size() < SHOWN_LOCATIONS) shown.push_back(shownPath::of(path) + ":" + std::to_string(number));
		});
	}
	if(total == 0) return "";
	const long long unshown = total - static_cast<long long>(shown.size());
	if(unshown > 0) shown.push_back(std::to_string(unshown) + " more");
	return linesFound(total, insideMatches) + " in files include=\"" + includes.given() + "\" left out"
		+ uncounted(insideMatches) + ": "
		+ text::join(", ", shown) + "; add " + text::join(", ", Strings(globs.begin(), globs.end()))
			+ " to include to search them";
}

matchesOutside::matchesOutside(const searchedArea& area, const lineQuery& query, const Strings& includes,
	excludeList& excluded)
	: area(area), query(query), asked(area.namesAsked(includes)), excluded(excluded) {
	for(const std::string& folder : area.wholeFolders) passedOver.insert(realPath(folder));
	const Strings settled = area.realSettled();
	passedOver.insert(settled.begin(), settled.end());
}

std::string matchesOutside::words(long long insideMatches) {
	const std::string project = projectRoot();
	if(project.empty()) return "";
	root = project;
	excluded.searchFrom(project);
	walkProject();
	readWalked();
	if(byFolder.empty()) return "";
	byFolder.sort([](const auto& left, const auto& right) { return left.second > right.second; });
	const std::vector<long long> counts = byFolder.values();
	const long long total = std::accumulate(counts.begin(), counts.end(), 0LL);
	Strings shown;
	for(const std::string& given : area.asGiven()) shown.push_back(shownPath::of(given));
	std::string words = linesFound(total, insideMatches) + " outside " + text::join(", ", shown)
		+ uncounted(insideMatches) + ": "
		+ text::join(", ", whereOutside(total));
	if(filesRead >= MOST_FILES) words += " (the look outside stopped at " + std::to_string(MOST_FILES) + " files)";
	return words + "; add those folders to files to search them";
}

Strings matchesOutside::lines() const {
	if(texts.size() > SHOWN_LINES) return {};
	return texts;
}

Strings matchesOutside::whereOutside(long long total) const {
	if(total <= static_cast<long long>(SHOWN_LOCATIONS)) return locations;
	Strings shown;
	for(const auto& [folder, count] : byFolder) {
		if(shown.size() < SHOWN_FOLDERS) shown.push_back(folder + " (" + std::to_string(count) + ")");
	}
	if(byFolder.size() > SHOWN_FOLDERS) {
		shown.push_back(quantity::of(byFolder.size() - SHOWN_FOLDERS, "more folder", "more folders"));
	}
	return shown;
}

std::string matchesOutside::projectRoot() const {
	std::string working = files::currentFolder();
	if(working == "/") working = "";
	for(const std::string& candidate : {shownPath::base(), workTree(realPath(area.folders()[0])), working}) {
		if(candidate.empty()) continue;
		const std::string project = realPath(candidate);
		if(!project.empty() && holdsEverySearched(project)) return project;
	}
	return "";
}

bool matchesOutside::holdsEverySearched(const std::string& candidate) const {
	const bool holdsWhole = std::ranges::all_of(area.wholeFolders,
		[&](const std::string& folder) { return files::isInside(realPath(folder), candidate); });
	return holdsWhole && std::ranges::all_of(area.globFolders, [&](const std::string& folder) {
		const std::string path = realPath(folder);
		return path == candidate || files::isInside(path, candidate);
	});
}

void matchesOutside::walkProject() {
	descent<std::string, files::entry> way;
	way.enter(root, entriesOf(root));
	while(filesRead < MOST_FILES && way.next()) {
		const auto& [name, kindBits] = way.entry();
		if(text::isOneOf(name, skippedFolders::NOT_OWN_CODE)) continue;
		const std::string path = givenPath::under(way.folder(), name);
		if(passedOver.contains(path) || excluded.excludes(path)) continue;
		const walkedEntry entry(path, kindBits);
		if(entry.isFolder()) {
			way.enter(path, entriesOf(path));
		} else if(entry.isFile() && asked.holds(name)) {
			unread.push_back({path, way.folder()});
			if(filesRead + unread.size() >= MOST_FILES) readWalked();
		}
	}
}

void matchesOutside::readWalked() {
	enum outcome { PASSED_OVER, MATCHES_NOTHING, MATCHES };
	const std::size_t fileCount = unread.size();
	std::vector<outcome> outcomes(fileCount, PASSED_OVER);
	const long long cost = static_cast<long long>(fileCount) * parallelWork::FILE_COST_BYTES;
	parallelWork::each(fileCount, cost, [&](std::size_t index) {
		const std::optional<std::string> text = smallText::of(unread[index].path);
		if(!text) return true;
		outcomes[index] = MATCHES_NOTHING;
		if(query.matcher.matchesIn(*text)) outcomes[index] = MATCHES;
		return true;
	});
	for(std::size_t index = 0; index < fileCount; index++) {
		if(outcomes[index] != PASSED_OVER) filesRead++;
		if(outcomes[index] == MATCHES) count(unread[index]);
	}
	unread.clear();
}

void matchesOutside::count(const outsideFile& file) {
	const std::string shownFolder = shownPath::from(root, file.folder);
	query.matcher.each(smallText::of(file.path).value_or(""), [&](long long number, std::string_view line) {
		if(!query.filter.keeps(line)) return;
		byFolder[shownFolder]++;
		if(texts.size() > SHOWN_LINES) return;
		const std::string location = files::below(root, file.path) + ":" + std::to_string(number);
		texts.push_back(location + ":" + utf8Text::clipped(line, LINE_WIDTH));
		if(locations.size() <= SHOWN_LOCATIONS) locations.push_back(location);
	});
}
