#include "pathGlob.h"

#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "json.h"
#include "nameGlobs.h"
#include "regex.h"
#include "shownPath.h"
#include "treeWalk.h"
#include "unreadableFolder.h"
#include "wording.h"

#include <algorithm>
#include <fnmatch.h>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace {
	const std::string BRACKET = "~[\\[\\]]~";
	const std::string SPECIAL = "~[\\[\\]*?\\\\]~";
	const std::string GLOBSTAR = "**";
	// foldersOf calls itself for each.
	constexpr long long MOST_GLOBSTARS = 100;

	std::string joinedPath(const std::string& folder, const std::string& rest) {
		return text::trimRight(folder, "/") + "/" + rest;
	}

	// The same where '' stands for the current folder.
	std::string pathIn(const std::string& folder, const std::string& rest) {
		if(folder.empty()) return rest;
		return joinedPath(folder, rest);
	}

	std::string folderToRead(const std::string& folder) {
		if(folder.empty()) return ".";
		return folder;
	}

	Strings foldersAmong(Strings paths) {
		std::erase_if(paths, [](const std::string& path) { return !files::isFolder(path); });
		return paths;
	}

	// What the globs of one call find, which often differ in their last names alone.
	class folderWalks {
	public:
		Strings matching(const std::string& glob) { return files::matching(glob, closed); }

		// Names the folders that the globs and walks came to and could not read, each once.
		void reportClosed() const {
			Strings distinct;
			std::unordered_set<std::string> known;
			for(const std::string& folder : closed) {
				if(known.insert(folder).second) distinct.push_back(folder);
			}
			if(!distinct.empty()) ftReport::reading("could not read " + unreadableFolder::listed(distinct));
		}

		// globstarFolders::below(), each folder walked once.
		const Strings& below(const std::string& base) {
			const auto known = walks.find(base);
			if(known != walks.end()) return known->second;
			return walks.emplace(base, globstarFolders::below(base, closed)).first->second;
		}

	private:
		Strings closed;
		std::unordered_map<std::string, Strings> walks;
	};

	// The folders the segments before the first ** name: '' for a pattern that starts with it, read from here.
	Strings globstarBases(const Strings& before, folderWalks& walks) {
		if(before.empty()) return {""};
		const std::string prefix = text::join("/", before);
		if(prefix.empty()) return {"/"};
		return foldersAmong(walks.matching(prefix));
	}

	// The folders and every folder below them, each once. One found below another is not walked again, or a pattern of a
	// few ** would take hours, but it is when the walk that found it was cut short.
	Strings foldersBelow(const Strings& bases, folderWalks& walks) {
		Strings folders;
		std::unordered_set<std::string> known;
		std::unordered_set<std::string> walked;
		for(const std::string& base : bases) {
			if(walked.contains(base)) continue;
			const Strings& below = walks.below(base);
			if(below.size() < globstarFolders::MOST_FOLDERS) walked.insert(below.begin(), below.end());
			for(const std::string& folder : below) {
				if(known.insert(folder).second) folders.push_back(folder);
			}
		}
		return folders;
	}

	// What the pattern matches in any of the folders. A folder found is no pattern, though its name may read as one:
	// app/[id].
	Strings matchesIn(const Strings& folders, const std::string& pattern, folderWalks& walks) {
		Strings found;
		for(const std::string& folder : folders) {
			const Strings matching = walks.matching(pathIn(regex::replace(SPECIAL, "\\\\$0", folder), pattern));
			found.insert(found.end(), matching.begin(), matching.end());
		}
		return found;
	}

	// A ** path segment stands for zero or more folders, as git, rg and bash's globstar read it: glob() reads
	// it as one *, so src/**/*.php took one level only and dropped every file deeper without a word (measured:
	// 23 of 30 files searched, the one that renamed the word among those left out).
	Strings matchesOf(const std::string& pattern, folderWalks& walks) {
		Strings segments = text::split("/", pattern);
		const bool endsInStar = segments.back() == GLOBSTAR;
		if(endsInStar) segments.push_back("*");
		const auto end = segments.end();
		auto star = std::find(segments.begin(), end, GLOBSTAR);
		if(star == end) return walks.matching(pattern);
		Strings folders = foldersBelow(globstarBases(Strings(segments.begin(), star), walks), walks);
		auto rest = star + 1;
		while((star = std::find(rest, end, GLOBSTAR)) != end) {
			const Strings between(rest, star);
			if(!between.empty()) {
				folders = foldersBelow(foldersAmong(matchesIn(folders, text::join("/", between), walks)), walks);
			}
			rest = star + 1;
		}
		Strings found = matchesIn(folders, text::join("/", Strings(rest, end)), walks);
		if(endsInStar) std::erase_if(found, [](const std::string& path) { return !files::isFile(path); });
		std::sort(found.begin(), found.end());
		found.erase(std::unique(found.begin(), found.end()), found.end());
		return found;
	}

	Strings expandedOne(const std::string& pattern, folderWalks& walks) {
		if(text::contains(pattern, "[")) {
			const Strings literal = matchesOf(regex::replace(BRACKET, "\\\\$0", pattern), walks);
			if(!literal.empty()) return literal;
		}
		return matchesOf(pattern, walks);
	}

	// The globs a pattern's brace lists name.
	Strings globsOf(const std::string& pattern) {
		Strings globs = nameGlobs::expanded(pattern);
		for(const std::string& glob : globs) {
			const Strings segments = text::split("/", glob);
			const long long globstars = std::count(segments.begin(), segments.end(), GLOBSTAR);
			if(globstars <= MOST_GLOBSTARS) continue;
			fail("a pattern may have " + std::to_string(MOST_GLOBSTARS) + " folders named **, and this one has "
				+ std::to_string(globstars) + "; one ** stands for any number of folders");
		}
		return globs;
	}

	Strings expanded(const std::string& pattern, folderWalks& walks) {
		Strings found;
		std::unordered_set<std::string> known;
		for(const std::string& glob : globsOf(pattern)) {
			for(const std::string& path : expandedOne(glob, walks)) {
				if(known.insert(path).second) found.push_back(path);
			}
		}
		return found;
	}

	// The folders a pattern's folder part names, '' for the current one: itself when it is no pattern, else what it
	// expands to, which for one that ends in ** is every folder below, not every file.
	Strings foldersOf(const std::string& folder, folderWalks& walks) {
		if(folder.empty()) return {folder};
		if(files::nameOf(folder) == GLOBSTAR) {
			std::string above;
			if(text::contains(folder, "/")) above = files::folderOf(folder);
			return foldersBelow(foldersOf(above, walks), walks);
		}
		if(pathGlob::isPattern(folder)) return foldersAmong(expanded(folder, walks));
		return foldersAmong({folder});
	}

	// The last names of the globs that share a folder part, each with its place among the globs.
	class lastNames {
	public:
		void add(const std::string& name, std::size_t place) {
			if(name.find_first_of("*?[\\") == text::npos) {
				plain.emplace(text::lower(name), place);
			} else {
				patterns.emplace_back(name, place);
			}
		}

		// The place of the first that an entry's name matches in any case.
		std::optional<std::size_t> placeOf(const std::string& entry) const {
			std::optional<std::size_t> first;
			const auto known = plain.find(text::lower(entry));
			if(known != plain.end()) first = known->second;
			for(const auto& [pattern, place] : patterns) {
				if(first && *first < place) break;
				if(fnmatch(pattern.c_str(), entry.c_str(), FNM_CASEFOLD | FNM_PERIOD) == 0) return place;
			}
			return first;
		}

	private:
		// Those without a wildcard, in lower case: a brace list can name thousands.
		std::unordered_map<std::string, std::size_t> plain;
		std::vector<std::pair<std::string, std::size_t>> patterns;
	};

	orderedMap<std::string, lastNames> namesByFolder(const Strings& globs) {
		orderedMap<std::string, lastNames> names;
		const std::size_t globCount = globs.size();
		for(std::size_t place = 0; place < globCount; place++) {
			// One for folders alone passed over no file for its case.
			if(globs[place].ends_with('/')) continue;
			std::string within;
			if(text::contains(globs[place], "/")) within = files::folderOf(globs[place]);
			names[within].add(files::nameOf(globs[place]), place);
		}
		return names;
	}

	// pathGlob::passedOverByCase(), in the order of the globs.
	Strings passedOver(const std::string& pattern, const Strings& found, folderWalks& walks) {
		std::vector<std::pair<std::size_t, std::string>> matched;
		for(const auto& [within, names] : namesByFolder(globsOf(pattern))) {
			for(const std::string& folder : foldersOf(within, walks)) {
				for(const std::string& entry : files::names(folderToRead(folder)).value_or(Strings())) {
					const std::optional<std::size_t> place = names.placeOf(entry);
					if(place) matched.emplace_back(*place, pathIn(folder, entry));
				}
			}
		}
		std::stable_sort(matched.begin(), matched.end(),
			[](const auto& left, const auto& right) { return left.first < right.first; });
		std::unordered_set<std::string> known(found.begin(), found.end());
		Strings passed;
		for(const auto& [place, path] : matched) {
			if(known.insert(path).second) passed.push_back(path);
		}
		return passed;
	}

	// The pattern with its last name in any case: raw/*.[cC][rR]2 for raw/*.cr2.
	std::string foldedLastName(const std::string& pattern) {
		const std::string folded = caseMisses::foldedGlob(files::nameOf(pattern));
		const std::size_t slash = pattern.rfind('/');
		if(slash == text::npos) return folded;
		return pattern.substr(0, slash + 1) + folded;
	}
}

bool pathGlob::isPattern(const std::string& path) {
	return path.find_first_of("*?[") != text::npos || nameGlobs::hasBraceList(path);
}

Strings pathGlob::expand(const std::string& pattern) {
	folderWalks walks;
	const Strings found = expanded(pattern, walks);
	walks.reportClosed();
	return found;
}

Strings pathGlob::expandNoting(const std::string& pattern, caseMisses& misses) {
	folderWalks walks;
	const Strings found = expanded(pattern, walks);
	walks.reportClosed();
	const std::string shown = shownPath::of(pattern);
	if(found.empty() && pattern.ends_with('/')) fail("no folder matches " + shown);
	caseMisses passed;
	for(const std::string& missed : passedOver(pattern, found, walks)) {
		if(files::isFile(missed)) passed.add(missed, {shown});
	}
	if(found.empty()) fail("no file matches " + shown + passed.clause(caseSelector(passed)));
	misses.absorb(passed);
	return found;
}

Strings pathGlob::passedOverByCase(const std::string& pattern, const Strings& found) {
	folderWalks walks;
	return passedOver(pattern, found, walks);
}

std::string pathGlob::caseSelector(const caseMisses& misses) {
	if(!misses.areTakenByFoldedGlobs()) return "";
	Strings folded;
	for(const std::string& pattern : misses.globs()) folded.push_back(foldedLastName(pattern));
	return "files=" + Json(folded).plain();
}

Strings globstarFolders::below(const std::string& base, Strings& closed) {
	Strings folders = {base};
	Strings pending = {base};
	bool isCut = false;
	while(!pending.empty() && !isCut) {
		const std::string folder = pending.back();
		pending.pop_back();
		const std::optional<std::vector<files::entry>> entries = files::entries(folderToRead(folder));
		if(!entries || !unreadableFolder::canEnter(folderToRead(folder))) {
			closed.push_back(folderToRead(folder));
			continue;
		}
		for(const auto& [name, kindBits] : *entries) {
			const std::string path = pathIn(folder, name);
			if(name[0] == '.' || !walkedEntry(path, kindBits).isFolder()) continue;
			isCut = folders.size() == MOST_FOLDERS;
			if(isCut) break;
			folders.push_back(path);
			pending.push_back(path);
		}
	}
	if(isCut) {
		ftReport::reading(shownPath::of(pathIn(base, "**")) + " covers only the first "
			+ quantity::readable(std::ssize(folders), "folder", "folders")
			+ " found there; name a folder further down to reach the rest");
	}
	return folders;
}
