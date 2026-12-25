#pragma once
#include "argParser.h"
#include "nameGlobList.h"
#include "timeBound.h"
#include "treeWalk.h"

#include <optional>
#include <string>

// What ft find matches on: a name glob, a type, a size bound, and modified after or before a moment.
class findCriteria {
public:
	explicit findCriteria(const flagValues& flags);

	// Whether every criterion admits the entry. One the name globs turn away only for its letter case, while every
	// other criterion admits it, is kept for the case note.
	bool accepts(const walkedEntry& entry);
	// For nameLookAlikes::endingAlike(): whether a name glob or the name regex alone turned away an entry whose
	// name ends in digits as the matches' may, one being given and every other criterion admitting it.
	bool turnsAwayByNameOnly(const walkedEntry& entry);

	// The names the name globs passed over only for their letter case.
	const ::caseMisses& caseMisses() const { return names.caseMisses(); }
	// The argument that selects what name passed over by case: iname with the same globs; beside an iname,
	// which must match as well, name written in any case.
	std::string caseSelector() const;
	// name="*.[cC][rR]2" for name="*.cr2", for a command whose name has no form matched in any case.
	std::string foldedNameSelector() const { return names.foldedSelector(); }
	// "; 1 more file matches the regex in another letter case, not counted here: media/b.JPG; ...", '' for none.
	std::string regexCaseWords() const;
	// For a search that found nothing with a regex holding a slash: no name holds one.
	std::string pathRegexClause() const;
	// "; iname *.png matched nothing" for the name and iname pieces no name matched, '' when each matched.
	std::string unmatchedWords() const;

	bool narrows() const { return !words.empty(); }
	// "name *.log, type file, size +10M (over 10485760 bytes)"; 'anything' when nothing narrows the search.
	std::string described() const;

private:
	nameGlobList names;
	nameGlobList foldedNames;
	// A PCRE the name must match, '' for any name, and the regex as given.
	std::string nameRegex;
	std::string givenRegex;
	// Files the name regex turned away only for their letter case, every other criterion admitting them.
	Strings regexCaseMisses;
	// The S_IFMT bits of the type asked for, 0 for any.
	mode_t type = 0;
	std::optional<long long> over;
	std::optional<long long> under;
	std::optional<long long> exactly;
	std::optional<timeBound> newer;
	std::optional<timeBound> older;
	// The file whose names --samefile asks for.
	bool asksForOneFile = false;
	dev_t device = 0;
	ino_t inode = 0;
	Strings words;

	bool acceptsBesidesName(const std::string& name, const walkedEntry& entry);
	bool acceptsBesidesNames(const std::string& name, const walkedEntry& entry);
	// The criteria the entry itself is judged by: its type, time and size.
	bool admitsStatus(const walkedEntry& entry) const;
	// Than the one --samefile asks for.
	bool isAnotherFile(const walkedEntry& entry) const;
	bool regexTakesInAnyCase(const std::string& name) const;
	bool filtersSize() const { return over || under || exactly; }
	bool filtersTime() const { return newer || older; }
	std::string bothNamesWords() const;
	void setSameFile(const std::string& given);
	void setType(const std::string& given);
	void setSize(const std::string& size);
};
