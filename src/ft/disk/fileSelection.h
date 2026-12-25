#pragma once
#include "excludeList.h"
#include "findCriteria.h"

#include <string>

// The files a command picks, described as ft find describes them: name and iname globs, a size, a type,
// names to exclude (a folder so named is not entered), and whether the walk enters the bulky folders.
// ft find, hash and du take these parameters through it, so a file set described to one serves them all.
class fileSelection {
public:
	// The parameters, for a command's spec(); allWords says what all=true walks into for that command.
	static Json params(const std::string& allWords);
	// The shared description alone, for a command whose other flags mean something else (du's newer).
	static fileSelection shared(const flagValues& flags, const Strings& bulkyFolders);

	fileSelection(const findCriteria& criteria, const flagValues& flags, const Strings& bulkyFolders);
	// The walk holds this object's exclude list.
	fileSelection(const fileSelection&) = delete;
	fileSelection& operator=(const fileSelection&) = delete;

	// One walk for the whole run, so what it passed over adds up across the paths walked.
	treeWalk& walk() { return walked; }
	const treeWalk& walk() const { return walked; }
	// For the globs among the paths a command was given.
	excludeList& excludes() { return excluded; }

	bool accepts(const walkedEntry& entry);
	// For an entry accepts() turned away: findCriteria::turnsAwayByNameOnly().
	bool nameRuleTurnsAway(const walkedEntry& entry);

	bool narrows() const { return criteria.narrows() || !excluded.isEmpty(); }
	// "; iname *.png matched nothing; exclude media/x matched nothing" after a verdict, '' when every
	// piece matched.
	std::string unmatchedWords() const { return criteria.unmatchedWords() + excluded.unmatchedWords(); }
	// "; the regex is tested on each file's name, not its path" for a regex holding a slash, else ''.
	std::string pathRegexClause() const { return criteria.pathRegexClause(); }
	std::string regexCaseWords() const { return criteria.regexCaseWords(); }
	// The note on the files name passed over only for their letter case, after a verdict.
	void writeCaseNote() const;
	// The same words as a clause, for a noResult.
	std::string caseClause() const;
	// "name *.log, size +1M (over 1048576 bytes), excluding .*,tmp"; 'anything' when nothing narrows the set.
	std::string described() const;

private:
	findCriteria criteria;
	excludeList excluded;
	treeWalk walked;
};
