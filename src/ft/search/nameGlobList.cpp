#include "nameGlobList.h"

#include "fail.h"
#include "nameGlobs.h"

#include <algorithm>
#include <fnmatch.h>

nameGlobList nameGlobList::exact(const std::string& spec) {
	return nameGlobList("name", 0, spec);
}

nameGlobList nameGlobList::included(const std::string& spec) {
	return nameGlobList("include", 0, spec);
}

nameGlobList nameGlobList::anyCase(const std::string& spec) {
	return nameGlobList("iname", FNM_CASEFOLD, spec);
}

nameGlobList::nameGlobList(const std::string& param, int matchFlags, const std::string& spec)
	: param(param), matchFlags(matchFlags) {
	for(const std::string& entry : nameGlobs::fileEntries(spec)) {
		if(text::contains(entry, "\"")) {
			fail(param + " got '" + spec + "', whose piece '" + entry + "' holds a quote, as JSON does and no file glob does;"
				" give the globs joined by commas: " + param + "=\"*.jpg,*.png\"");
		}
		const bool isRepeat = std::any_of(pieces.begin(), pieces.end(),
			[&](const piece& known) { return known.given == entry; });
		if(!isRepeat) pieces.push_back({entry, nameGlobs::expanded(entry)});
	}
}

Strings nameGlobList::globs() const {
	Strings all;
	for(const piece& piece : pieces) all.insert(all.end(), piece.globs.begin(), piece.globs.end());
	return all;
}

std::string nameGlobList::given() const {
	Strings listed;
	for(const piece& piece : pieces) listed.push_back(piece.given);
	return text::join(",", listed);
}

std::string nameGlobList::foldedSelector() const {
	if(!missedByCase.areTakenByFoldedGlobs()) return "";
	return param + "=\"" + caseMisses::foldedGlob(given()) + "\"";
}

bool nameGlobList::admits(const std::string& name) {
	if(isEmpty()) return true;
	bool isAdmitted = false;
	for(piece& piece : pieces) {
		if(!nameGlobs::anyMatch(name, piece.globs, matchFlags)) continue;
		piece.hasMatched = true;
		isAdmitted = true;
	}
	return isAdmitted;
}

Strings nameGlobList::piecesInAnyCase(const std::string& name) const {
	Strings matching;
	if(matchFlags == FNM_CASEFOLD) return matching;
	for(const piece& piece : pieces) {
		if(nameGlobs::anyMatch(name, piece.globs, FNM_CASEFOLD)) matching.push_back(piece.given);
	}
	return matching;
}

std::string nameGlobList::unmatchedWords() const {
	const Strings missed = missedByCase.globs();
	Strings unmatched;
	bool hasMatched = false;
	for(const piece& piece : pieces) {
		if(piece.hasMatched) hasMatched = true;
		if(!piece.hasMatched && !text::isOneOf(piece.given, missed)) unmatched.push_back(piece.given);
	}
	if(!hasMatched || unmatched.empty()) return "";
	return "; " + param + " " + text::join(", ", unmatched) + " matched nothing";
}
