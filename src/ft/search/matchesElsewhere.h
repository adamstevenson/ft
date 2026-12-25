#pragma once
#include "askedNames.h"
#include "lineQuery.h"
#include "orderedMap.h"
#include "text.h"

#include <string>
#include <unordered_set>
#include <vector>

class excludeList;
class nameGlobList;
struct searchedArea;

// Matches of a search's patterns in the walked text files its include globs turned away. Measured: a search for the
// importers of a folder's exports, run with include="*.ts,*.js" over a tree that also held .tsx files, missed the one
// importer in a .tsx file, and the export it imported was reported as imported nowhere.
class matchesLeftOut {
public:
	// "1 more matching line in files include=\"*.ts,*.js\" left out, not counted here: web/a.tsx:1; add *.tsx to
	// include to search them"; '' when no file turned away matches. insideMatches: the matches the search found.
	static std::string words(const Strings& paths, const lineQuery& query, const nameGlobList& includes,
		long long insideMatches);
};

// Matches of a search's patterns in the project's files that the searched folders leave out. The project is the
// call's base, else the git work tree, else the caller's working folder, when every searched folder lies inside it.
// Measured: a search of web/src for a function's callers missed two callers in web/app, and its answer read as the
// whole list; then, with absolute paths and no base or git, the note never fired and runs missed 3 of 8 calls; then a
// search of web/src/**/*.ts, a glob and no folder, went without it and missed the calls in web/app/[id].tsx.
class matchesOutside {
public:
	// includes and excluded: the globs of the search, which hold for what lies around it too.
	matchesOutside(const searchedArea& area, const lineQuery& query, const Strings& includes, excludeList& excluded);

	// "3 more matching lines outside web/src, not counted here: web/app/a.tsx:4, ...; add those folders to files to
	// search them", by folder when there are more than a few; '' when there is no project around the folders or no
	// match outside them. insideMatches: the matches the search found.
	std::string words(long long insideMatches);
	// "web/app/a.tsx:4:\tconst total = parseDuration('1h');" for each matching line outside, once words() has looked;
	// none when there are more than a few.
	Strings lines() const;

private:
	struct outsideFile {
		std::string path;
		std::string folder;
	};

	const searchedArea& area;
	lineQuery query;
	askedNames asked;
	excludeList& excluded;
	// Met by the walk and not read yet.
	std::vector<outsideFile> unread;
	// The project's folder.
	std::string root;
	// The real paths the walk passes over: the folders searched whole, and what the search settled one by one.
	std::unordered_set<std::string> passedOver;
	std::size_t filesRead = 0;
	orderedMap<std::string, long long> byFolder;
	// "web/app/[id].tsx:4" for the first matching lines outside, one more than are shown.
	Strings locations;
	// Those lines with their text, one more than are shown.
	Strings texts;

	// The call's base, the git work tree or the working folder (never /), when it holds every folder searched whole
	// without being one, and every folder a glob was searched from; else ''.
	std::string projectRoot() const;
	bool holdsEverySearched(const std::string& candidate) const;
	void walkProject();
	void readWalked();
	void count(const outsideFile& file);
	// Each matching line outside by file and line when there are few, else each folder with its count.
	Strings whereOutside(long long total) const;
};
