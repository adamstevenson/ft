#include "fileSelection.h"

#include "ftSchema.h"

namespace {
	Strings skippedBy(const flagValues& flags, const Strings& bulkyFolders) {
		if(flags.has("--all")) return {};
		return bulkyFolders;
	}
}

Json fileSelection::params(const std::string& allWords) {
	return Json::object({
		{"name", sharedParams::param("name", Json::object({{"cli", "--name"}, {"placeholder", "glob"}}))},
		{"iname", sharedParams::param("iname",
			Json::object({{"cli", "--iname"}, {"placeholder", "glob"}, {"bare", true}}))},
		{"size", sharedParams::param("size",
			Json::object({{"cli", "--size"}, {"placeholder", "+N|-N|N"}, {"bare", true}}))},
		{"type", sharedParams::param("type",
			Json::object({{"cli", "--type"}, {"placeholder", "f|d|l"}, {"bare", true}}))},
		{"exclude", sharedParams::param("exclude", Json::object({{"cli", "--exclude"}, {"placeholder", "glob"}}))},
		{"all", Json::object({{"type", "boolean"}, {"cli", "--all"}, {"description", allWords}})},
	});
}

fileSelection fileSelection::shared(const flagValues& flags, const Strings& bulkyFolders) {
	return fileSelection(findCriteria(flags.only({"--name", "--iname", "--size", "--type"})), flags, bulkyFolders);
}

fileSelection::fileSelection(const findCriteria& criteria, const flagValues& flags, const Strings& bulkyFolders)
	: criteria(criteria), excluded(flags.text("--exclude")), walked(skippedBy(flags, bulkyFolders)) {
	walked.exclude(excluded);
}

bool fileSelection::accepts(const walkedEntry& entry) {
	return !excluded.excludes(entry.path()) && criteria.accepts(entry);
}

bool fileSelection::nameRuleTurnsAway(const walkedEntry& entry) {
	return !excluded.excludes(entry.path()) && criteria.turnsAwayByNameOnly(entry);
}

void fileSelection::writeCaseNote() const {
	criteria.caseMisses().writeNote(criteria.caseSelector());
}

std::string fileSelection::caseClause() const {
	return criteria.caseMisses().clause(criteria.caseSelector());
}

std::string fileSelection::described() const {
	if(excluded.isEmpty()) return criteria.described();
	const std::string excluding = "excluding " + excluded.described();
	if(!criteria.narrows()) return excluding;
	return criteria.described() + ", " + excluding;
}
