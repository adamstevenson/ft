#pragma once
#include "distinctPlaces.h"
#include "fileSelection.h"
#include "orderedMap.h"

#include <string>
#include <unordered_set>

// The files ft mv and ft rm select by a rule instead of by name: in each folder given, the files (never a
// folder) whose name matches the name globs and the regex, matched as ft find matches them. Only a folder's
// own files unless recursive; matches below it are kept apart, so the answer names what recursive=true would
// add. A symlink to a folder is that folder. A file given beside the folders is selected when its own name matches.
class ruleSelection {
public:
	// The parameters, for the spec() of ft mv and ft rm: put after their own with Json::with().
	static Json params();
	// Whether a call selects by rule: a name or a regex makes its paths folders to select in.
	static bool asked(const flagValues& flags) { return flags.has("--name") || flags.has("--regex"); }

	explicit ruleSelection(const flagValues& flags);

	// The files the rule selects among and under the paths given, in the order the walk meets them, each once.
	Strings pick(const Strings& given);
	// "selected in build/ by name *.tmp,*~": where and by what rule, for the verdict.
	std::string described() const;
	// The whole answer of a rule that selected nothing; done says what did not happen ('moved').
	std::string nothingSentence(const std::string& done) const;
	// The notes after a selection's rows: the files name passed over by case, the matches below that
	// recursive=true would add, the files left behind, and what the walk did not see.
	void notes() const;

private:
	findCriteria criteria;
	bool recursive;
	treeWalk walk;
	Strings roots;
	distinctPlaces places;
	// Where the roots are.
	std::unordered_set<std::string> rootPlaces;
	// Matching files below a folder given, which a selection without recursive leaves where they are.
	Strings below;
	long long searched = 0;
	// The files the rule looked at and did not select, each with the root it was found in, so the answer can
	// name them, those holding the rule's literal first.
	orderedMap<std::string, std::string> left;
	// The numberedEnding of the names selected. A file left behind that ends so too was most likely meant.
	std::string selectedEnding;
	std::string literal;

	void addRoot(const std::string& root);
	void consider(const walkedEntry& entry, const std::string& root, Strings& selected);
	bool isSelectable(const std::string& path) const;
	caseMisses selectableCaseMisses() const;
	std::string leftWords() const;
	std::string alikeWords() const;
	std::string belowWords() const;
	std::string where() const;
};

// Where a move by rule sends each file: to as given, its {1}, {2}... filled in from the regex's groups on the
// file's name ({0} the whole match). A to that ends in / or names an existing folder takes the file under its
// own name. A group the regex does not capture, or one read with no regex, is refused before anything moves.
class destinationTemplate {
public:
	destinationTemplate(const std::string& destination, const std::string& bareRegex);

	// Whether to reads the regex's groups, so each file's folder is known only once its name is matched.
	bool readsGroups() const { return !regex.empty(); }
	// Whether to reads {0}, the regex's whole match, which a caller may take for the file name.
	bool readsWholeMatch() const { return text::contains(destination, "{0}"); }
	std::string destinationOf(const std::string& path) const;

private:
	std::string destination;
	// The regex, delimited, when to reads its groups; '' when to is the same for every file.
	std::string regex;

	std::string filledIn(const std::string& name) const;
};
