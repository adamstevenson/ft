#include "ruleSelection.h"

#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "givenPath.h"
#include "numberedEnding.h"
#include "patternLiteral.h"
#include "regex.h"
#include "regexTools.h"
#include "shownPath.h"
#include "skippedFolders.h"
#include "wording.h"

#include <algorithm>
#include <optional>

namespace {
	const std::string UNSEEN_HINT = "give one as a path to select in it";
	const std::string GROUP = "~\\{(\\d+)\\}~";

	// The longest text a selected name must hold: the regex's literal, else the name globs' longest plain run.
	std::string literalOf(const flagValues& flags) {
		if(flags.has("--regex")) return patternLiteral::longest(flags.text("--regex"));
		std::string longest;
		for(const std::string& run : regex::split("~[*?\\[\\]{},]+~", flags.text("--name"))) {
			if(run.size() > longest.size()) longest = run;
		}
		return longest;
	}

	// The path as named from the folder given it was found in; a file given is its own name.
	std::string nameUnder(const std::string& path, const std::string& root) {
		const std::string below = files::below(root, path);
		if(below.empty()) return shownPath::onOneLine(files::nameOf(path));
		return shownPath::onOneLine(below);
	}

	// The highest group number the template reads, nothing when it reads none.
	std::optional<long long> highestGroup(const std::string& destination) {
		std::optional<long long> highest;
		for(const regex::match& group : regex::all(GROUP, destination)) {
			highest = std::max(highest.value_or(0), text::toInteger(group[1]));
		}
		return highest;
	}
}

Json ruleSelection::params() {
	return Json::object({
		{"name", sharedParams::param("name", Json::object({{"cli", "--name"}, {"placeholder", "glob"}}))},
		{"regex", Json::object({{"type", "string"}, {"cli", "--regex"}, {"placeholder", "pcre"}, {"terse", true},
			{"description", "PCRE on the file name"}})},
		{"recursive", Json::object({{"type", "boolean"}, {"cli", "--recursive"}, {"terse", true},
			{"description", "Select below the folders too"}})},
	});
}

ruleSelection::ruleSelection(const flagValues& flags)
	: criteria(flags.only({"--name", "--regex"})), recursive(flags.has("--recursive")), walk(skippedFolders::BULKY),
	literal(literalOf(flags)) {}

Strings ruleSelection::pick(const Strings& given) {
	for(const std::string& path : given) addRoot(givenPath::existing(path));
	Strings selected;
	for(const std::string& root : roots) {
		if(files::isFolder(root)) {
			walk.entries(root, [&](const walkedEntry& entry) { consider(entry, root, selected); });
		} else {
			consider(walkedEntry(root), root, selected);
		}
	}
	selectedEnding = numberedEnding::of(selected);
	return selected;
}

void ruleSelection::addRoot(const std::string& root) {
	roots.push_back(root);
	if(files::isFolder(root)) {
		rootPlaces.insert(files::resolved(root).value_or(root));
	} else {
		rootPlaces.insert(places.of(root));
	}
}

void ruleSelection::consider(const walkedEntry& entry, const std::string& root, Strings& selected) {
	if(entry.isFolder() || !places.add(entry.path())) return;
	const bool inScope = isSelectable(entry.path());
	if(inScope) searched++;
	if(!criteria.accepts(entry)) {
		if(inScope) left[entry.path()] = root;
	} else if(inScope) {
		selected.push_back(entry.path());
	} else {
		below.push_back(entry.path());
	}
}

std::string ruleSelection::described() const {
	return "selected " + where() + " by " + criteria.described() + criteria.unmatchedWords();
}

std::string ruleSelection::nothingSentence(const std::string& done) const {
	std::string sentence = "no file " + where() + " matches " + criteria.described() + " (searched "
		+ quantity::of(searched, "file", "files") + "); nothing was " + done + criteria.pathRegexClause();
	if(!below.empty()) sentence += "; " + belowWords();
	sentence += selectableCaseMisses().clause(criteria.foldedNameSelector());
	if(!left.empty()) sentence += "; " + leftWords();
	return sentence + walk.unseenWords(UNSEEN_HINT);
}

void ruleSelection::notes() const {
	selectableCaseMisses().writeNote(criteria.foldedNameSelector());
	if(!below.empty()) ftReport::note(belowWords());
	if(!left.empty()) ftReport::note(leftWords());
	const std::string alike = alikeWords();
	if(!alike.empty()) ftReport::note(alike);
	walk.notes(UNSEEN_HINT);
}

// "left in inbox/: invoice 2026-01-22.csv, notes.txt (2 files the rule did not select)": by name, those holding
// the rule's literal (.csv) first.
std::string ruleSelection::leftWords() const {
	Strings names;
	for(const auto& [path, root] : left) names.push_back(nameUnder(path, root));
	std::sort(names.begin(), names.end());
	const auto holdsLiteral = [&](const std::string& name) {
		return !literal.empty() && text::contains(name, literal);
	};
	std::stable_partition(names.begin(), names.end(), holdsLiteral);
	return "left " + where() + ": " + briefList::of(names) + " ("
		+ quantity::of(names.size(), "file the rule did not select",
			"files the rule did not select") + ")";
}

// "left behind though it ends like the files selected (9999-99-99.csv): invoice 2026-01-22.csv; ...", or ''.
// Measured: Haiku read past such a name in the list of all files left.
std::string ruleSelection::alikeWords() const {
	if(selectedEnding.empty()) return "";
	Strings names;
	for(const auto& [path, root] : left) {
		if(numberedEnding::isOn(path, selectedEnding)) names.push_back(nameUnder(path, root));
	}
	if(names.empty()) return "";
	std::sort(names.begin(), names.end());
	return "left behind though ending like every file selected (" + selectedEnding + ", 9 for any digit): "
		+ briefList::of(names) + "; if the task means these too, widen the rule";
}

// The files name passed over by case among those the rule selects from, never those below without recursive.
caseMisses ruleSelection::selectableCaseMisses() const {
	return criteria.caseMisses().kept([this](const std::string& path) { return isSelectable(path); });
}

// Whether a file the walk met is one the rule selects from: any with recursive, else a root's own.
bool ruleSelection::isSelectable(const std::string& path) const {
	if(recursive) return true;
	const std::string place = places.of(path);
	return rootPlaces.contains(place) || rootPlaces.contains(files::folderOf(place));
}

std::string ruleSelection::where() const {
	Strings shown;
	for(const std::string& root : roots) shown.push_back(shownPath::marked(root));
	if(recursive) return "under " + briefList::of(shown);
	return "in " + briefList::of(shown);
}

// "not selected, in subfolders: inbox/archive/a.csv (1 matching file); recursive=true selects them too"
std::string ruleSelection::belowWords() const {
	return "not selected, in subfolders: " + briefList::ofPaths(below) + " ("
		+ quantity::of(below.size(), "matching file", "matching files")
		+ "); recursive=true selects them too";
}

destinationTemplate::destinationTemplate(const std::string& destination, const std::string& bareRegex)
	: destination(destination) {
	const std::optional<long long> highest = highestGroup(destination);
	if(!highest) return;
	const std::string reads = "to reads {" + std::to_string(*highest) + "}, ";
	if(bareRegex.empty()) {
		fail(reads + "a group of regex, but no regex was given; give regex with (groups), e.g."
			" regex=\"(\\d{4})-(\\d{2})\"");
	}
	regex = regexTools::delimit(bareRegex);
	const int captured = regexTools::captureGroupCount(bareRegex, "").value_or(0);
	if(*highest > captured) {
		fail(reads + "but regex captures " + quantity::of(captured, "group", "groups") + "; nothing was moved");
	}
}

std::string destinationTemplate::destinationOf(const std::string& path) const {
	const std::string name = files::nameOf(path);
	std::string to = destination;
	if(readsGroups()) to = filledIn(name);
	if(!text::endsWith(to, "/") && !files::isFolder(to)) return to;
	return givenPath::tidy(to) + "/" + name;
}

// {1} is the text group 1 matched in the name; one that took no part reads as ''.
std::string destinationTemplate::filledIn(const std::string& name) const {
	const regex::match groups = regex::first(regex, name).value_or(regex::match());
	return regex::replaceEach(GROUP, [&](const regex::match& read) {
		const long long number = text::toInteger(read[1]);
		if(std::to_string(number) != read[1]) return read[0];
		return groups[static_cast<std::size_t>(number)];
	}, destination);
}
