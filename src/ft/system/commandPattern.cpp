#include "commandPattern.h"

#include "ftReport.h"
#include "patternLimit.h"
#include "procTable.h"
#include "regex.h"
#include "regexTools.h"

namespace {
	const std::string ONE = "command line";
	const std::string MANY = "command lines";
}

commandPattern::commandPattern(const std::string& rawPattern) : pattern(regexTools::delimit(rawPattern)) {}

bool commandPattern::matches(const std::string& command) {
	if(!isGiven() || regex::matches(pattern, command)) return true;
	if(regex::lastFailed()) unchecked++;
	return false;
}

std::string commandPattern::matchedBy(long long pid, const std::string& command) {
	if(!isGiven()) return "";
	if(regex::matches(pattern, command)) return "argv";
	bool isUnchecked = regex::lastFailed();
	const std::string digits = std::to_string(pid);
	const std::optional<regex::match> found = regex::first(pattern, digits);
	if(found && (*found)[0] == digits) return "pid";
	const std::optional<std::string> folder = procTable::folderOf(pid);
	if(folder && regex::matches(pattern, *folder)) return FOLDER + *folder;
	if(folder && regex::lastFailed()) isUnchecked = true;
	if(isUnchecked) unchecked++;
	return "";
}

std::string commandPattern::uncheckedWords() const {
	return patternLimit::words(unchecked, ONE, MANY);
}

std::string commandPattern::uncheckedClause() const {
	return patternLimit::clause(unchecked, ONE, MANY);
}

void commandPattern::noteUnchecked() const {
	if(hasUnchecked()) ftReport::note(uncheckedWords());
}
