#include "findCriteria.h"

#include "absentPaths.h"
#include "fail.h"
#include "files.h"
#include "listingNotes.h"
#include "regex.h"
#include "regexTools.h"
#include "shownPath.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr std::size_t CASE_MISSES_SHOWN = 10;

	std::string dayAndMinute(long long time) {
		return wallClock::format("Y-m-d H:i", time);
	}
}

findCriteria::findCriteria(const flagValues& flags)
	: names(nameGlobList::exact(flags.text("--name"))), foldedNames(nameGlobList::anyCase(flags.text("--iname"))) {
	if(flags.has("--samefile")) setSameFile(flags.text("--samefile"));
	if(!names.isEmpty()) words.push_back("name " + text::join(",", names.globs()));
	if(!foldedNames.isEmpty()) words.push_back("name " + text::join(",", foldedNames.globs()) + " in any case");
	if(flags.has("--regex")) {
		givenRegex = flags.text("--regex");
		nameRegex = regexTools::delimit(givenRegex);
		words.push_back("name matching /" + givenRegex + "/");
	}
	if(flags.has("--type")) setType(flags.text("--type"));
	if(flags.has("--size")) setSize(flags.text("--size"));
	if(flags.has("--newer")) {
		newer = timeBound::from(flags.text("--newer"), "--newer");
		words.push_back("changed since " + dayAndMinute(newer->second()));
	}
	if(flags.has("--older")) {
		older = timeBound::from(flags.text("--older"), "--older");
		words.push_back("unchanged since " + dayAndMinute(older->second()));
	}
}

bool findCriteria::accepts(const walkedEntry& entry) {
	if(isAnotherFile(entry)) return false;
	const std::string name = files::nameOf(entry.path());
	if(names.admits(name)) {
		if(acceptsBesidesName(name, entry)) return true;
		if(regexTakesInAnyCase(name) && acceptsBesidesNames(name, entry)) regexCaseMisses.push_back(entry.path());
		return false;
	}
	const Strings pieces = names.piecesInAnyCase(name);
	if(!pieces.empty() && acceptsBesidesName(name, entry)) names.passOver(entry.path(), pieces);
	return false;
}

bool findCriteria::turnsAwayByNameOnly(const walkedEntry& entry) {
	if((nameRegex.empty() && names.isEmpty()) || isAnotherFile(entry)) return false;
	const std::string name = files::nameOf(entry.path());
	// iname notes every name it matches, whatever its ending.
	return foldedNames.admits(name) && nameLookAlikes::endsInShape(name) && admitsStatus(entry);
}

std::string findCriteria::caseSelector() const {
	if(foldedNames.isEmpty()) return "iname=\"" + names.given() + "\"";
	return foldedNameSelector();
}

std::string findCriteria::regexCaseWords() const {
	const std::size_t missed = regexCaseMisses.size();
	if(missed == 0) return "";
	Strings shown;
	const std::size_t named = std::min(missed, CASE_MISSES_SHOWN);
	for(std::size_t index = 0; index < named; index++) shown.push_back(shownPath::of(regexCaseMisses[index]));
	return "; " + quantity::of(missed, "more file matches", "more files match")
		+ " the regex in another letter case, not counted here: " + text::join(", ", shown)
		+ "; (?i) at the start of regex= takes them";
}

bool findCriteria::isAnotherFile(const walkedEntry& entry) const {
	return asksForOneFile && (entry.status().st_dev != device || entry.status().st_ino != inode);
}

bool findCriteria::regexTakesInAnyCase(const std::string& name) const {
	if(nameRegex.empty() || regex::matches(nameRegex, name)) return false;
	return regex::matches(nameRegex + "i", name);
}

bool findCriteria::acceptsBesidesName(const std::string& name, const walkedEntry& entry) {
	if(!nameRegex.empty() && !regex::matches(nameRegex, name)) return false;
	return acceptsBesidesNames(name, entry);
}

bool findCriteria::acceptsBesidesNames(const std::string& name, const walkedEntry& entry) {
	return foldedNames.admits(name) && admitsStatus(entry);
}

bool findCriteria::admitsStatus(const walkedEntry& entry) const {
	if(type != 0 && !entry.isOfKind(type)) return false;
	if(filtersSize() && !entry.isFile()) return false;
	// A name alone decides without the file's status, which takes a call of its own to read.
	if(!filtersTime() && !filtersSize()) return true;
	const struct stat& status = entry.status();
	if(newer && !newer->isBefore(status)) return false;
	if(older && !older->isAfter(status)) return false;
	if(exactly && status.st_size != *exactly) return false;
	if(over && status.st_size <= *over) return false;
	return !under || status.st_size < *under;
}

std::string findCriteria::pathRegexClause() const {
	if(!text::contains(givenRegex, "/")) return "";
	return "; the regex is tested on each file's name, not its path";
}

std::string findCriteria::unmatchedWords() const {
	return names.unmatchedWords() + foldedNames.unmatchedWords() + bothNamesWords();
}

// Given both, name and iname each must match, as find's -name and -iname do; a call that gave both most
// often meant iname alone.
std::string findCriteria::bothNamesWords() const {
	if(names.isEmpty() || foldedNames.isEmpty()) return "";
	return "; name and iname both apply, so a name must match each; drop name to match in any case";
}

std::string findCriteria::described() const {
	if(!narrows()) return "anything";
	return text::join(", ", words);
}

// find -samefile: the names of one file, its hard links; a symlink to it is another file.
void findCriteria::setSameFile(const std::string& given) {
	const std::optional<struct stat> status = files::linkStatus(given);
	if(!status) fail("--samefile: " + absentPaths::words({given}, "no such file"));
	asksForOneFile = true;
	device = status->st_dev;
	inode = status->st_ino;
	const std::string names = quantity::of(status->st_nlink, "name", "names");
	words.push_back("the same file as " + shownPath::of(given) + " (" + names + ")");
}

void findCriteria::setType(const std::string& given) {
	const orderedMap<std::string, std::pair<mode_t, std::string>> types = {{"f", {S_IFREG, "file"}},
		{"d", {S_IFDIR, "folder"}}, {"l", {S_IFLNK, "symlink"}}};
	const orderedMap<std::string, std::string> letters = {{"file", "f"}, {"folder", "d"}, {"directory", "d"},
		{"dir", "d"}, {"symlink", "l"}, {"link", "l"}};
	const auto* asked = types.find(letters.get(given, given));
	if(asked == nullptr) fail("--type takes f (file), d (folder) or l (symlink), not '" + given + "'");
	type = asked->first;
	words.push_back("type " + asked->second);
}

// +10M is over ten megabytes, -1k under one kilobyte, 4096c exactly 4096 bytes: find's -size form,
// its c suffix for bytes included. A unit counts whole: 10k is 10240 bytes, not find's 9217 to 10240.
void findCriteria::setSize(const std::string& size) {
	const std::string sign = size.substr(0, 1);
	if(sign != "+" && sign != "-") {
		exactly = byteSize::parse(size, "--size");
		words.push_back("size " + size + " (exactly " + std::to_string(*exactly) + " bytes)");
		return;
	}
	const long long bytes = byteSize::parse(size.substr(1), "--size");
	std::string bound = "over";
	if(sign == "+") {
		over = bytes;
	} else {
		under = bytes;
		bound = "under";
	}
	words.push_back("size " + size + " (" + bound + " " + std::to_string(bytes) + " bytes)");
}
