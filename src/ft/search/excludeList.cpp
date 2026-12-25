#include "excludeList.h"

#include "callerFolder.h"
#include "files.h"
#include "nameGlobs.h"

#include <algorithm>

namespace {
	std::string tidied(const std::string& path) {
		std::string tidy = path;
		if(text::startsWith(tidy, "./")) tidy.erase(0, 2);
		if(tidy.size() > 1) return text::trimRight(tidy, "/");
		return tidy;
	}

	// The folders a glob names before its first part that is a pattern: src for src/*/a.php, '' for none.
	std::string folderNamedBy(const std::string& glob) {
		const std::size_t pattern = glob.find_first_of("*?[{");
		if(pattern == text::npos) return files::folderOf(glob);
		const std::size_t slash = glob.substr(0, pattern).rfind('/');
		if(slash == text::npos) return "";
		return glob.substr(0, slash);
	}
}

excludeList::excludeList(const std::string& spec) {
	for(const std::string& given : nameGlobs::fileEntries(spec)) {
		const bool isRepeat = std::any_of(entries.begin(), entries.end(),
			[&](const entry& known) { return known.given == given; });
		if(isRepeat) continue;
		const std::string tidy = tidied(given);
		entries.push_back({given, text::contains(tidy, "/"), nameGlobs::expandedForPaths(tidy)});
	}
	if(!entries.empty()) searchFrom(callerFolder::path());
}

std::string excludeList::described() const {
	Strings listed;
	for(const entry& entry : entries) listed.push_back(entry.given);
	return text::join(",", listed);
}

void excludeList::searchFrom(const std::string& folder) {
	const std::string tidy = text::trimRight(folder, "/");
	if(!text::isOneOf(tidy, folders)) folders.push_back(tidy);
}

bool excludeList::excludes(const std::string& path) {
	bool isExcluded = false;
	for(entry& entry : entries) {
		if(!matches(entry, path)) continue;
		entry.hasMatched = true;
		isExcluded = true;
	}
	return isExcluded;
}

bool excludeList::excludesFound(const std::string& path, const std::string& glob) {
	if(isEmpty()) return false;
	const std::string named = folderNamedBy(glob);
	if(!named.empty()) searchFrom(named);
	std::size_t slash = path.find('/', path.find_first_not_of('/', named.size()));
	while(slash != text::npos) {
		if(excludes(path.substr(0, slash))) return true;
		slash = path.find('/', slash + 1);
	}
	return excludes(path);
}

std::string excludeList::unmatchedWords() const {
	Strings unmatched;
	for(const entry& entry : entries) {
		if(!entry.hasMatched) unmatched.push_back(entry.given);
	}
	if(unmatched.empty()) return "";
	return "; exclude " + text::join(", ", unmatched) + " matched nothing";
}

bool excludeList::matches(const entry& entry, const std::string& path) const {
	if(!entry.isPath) return nameGlobs::anyMatch(files::nameOf(path), entry.globs);
	if(nameGlobs::anyPathMatch(tidied(path), entry.globs)) return true;
	return std::any_of(folders.begin(), folders.end(), [&](const std::string& folder) {
		const std::string prefix = folder + "/";
		return text::startsWith(path, prefix) && nameGlobs::anyPathMatch(path.substr(prefix.size()), entry.globs);
	});
}
