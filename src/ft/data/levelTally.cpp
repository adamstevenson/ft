#include "levelTally.h"

#include "logLevels.h"
#include "regex.h"
#include "wording.h"

namespace {
	constexpr std::size_t CAUSES_SHOWN = 8;
	constexpr std::size_t CAUSE_WIDTH = 100;
	// "Caused by: java.io.IOException: disk full": the cause is what follows.
	const std::string CAUSED_BY = "~^\\s*Caused by:\\s*(.+)$~";
	const std::string TRACEBACK = "~^\\s*Traceback \\(~";
	// A Class: message line, or a bare class name, of an exception: java.net.SocketTimeoutException: x, ValueError: y.
	// A stack frame ("at ...", "File ...") has a space before any colon, so it is no match. Any other key: value line
	// looks the same, so it takes the ending of an exception's name or a package before a capitalized class.
	const std::string EXCEPTION_LINE = "~^\\s*(?=[A-Za-z_$])"
		"(?:[\\w$.]*(?:Exception|Error|Throwable|Fault|Exit|Interrupt|Warning)|(?:[\\w$]+\\.)+[A-Z][\\w$]*)(?::|$)~";
	// What a traceback ends in, and what follows Caused by:, is an exception whatever its name, as in
	// socket.timeout: timed out.
	const std::string NAME = "~^([A-Za-z_$][\\w$]*(?:\\.[\\w$]+)*)(?::|$)~";
	const std::string LEVEL_FIELD = "~^(?:\\[[^\\]]*\\]"
		"|[\\w.-]*(?:ERROR|ERR|CRITICAL|CRIT|FATAL|EMERGENCY|ALERT)\\b:?)\\s*~";

	// What an entry says once its timestamp and level field are cut.
	std::string messageOf(std::string_view line) {
		return text::trim(regex::replace(LEVEL_FIELD, "", logLevels::withoutTimestamp(line), 1));
	}
}

void levelTally::add(std::string_view line, long long number) {
	if(!logLevels::startsEntry(line)) {
		continueEntry(line);
		return;
	}
	closeEntry();
	const std::string level = logLevels::of(line);
	if(level.empty()) return;
	levelCount& counted = levels[level];
	if(counted.count == 0) {
		counted.firstNumber = number;
		counted.firstTime = logLevels::timestampOf(line);
	}
	counted.count++;
	counted.lastNumber = number;
	counted.lastLine = line;
	if(level == "ERROR") openError = errorEntry{messageOf(line), "", "", false};
}

// A line inside an ERROR entry's trace: the first exception line and the last Caused by: are kept.
void levelTally::continueEntry(std::string_view line) {
	if(!openError) return;
	std::vector<std::string_view> groups;
	if(regex::find(CAUSED_BY, line, groups)) {
		openError->causedBy = groups[1];
		return;
	}
	if(!openError->exception.empty()) return;
	if(regex::matches(TRACEBACK, line)) {
		openError->hasTraceback = true;
		return;
	}
	const bool endsTraceback = openError->hasTraceback && regex::matches(NAME, line);
	if(endsTraceback || regex::matches(EXCEPTION_LINE, line)) openError->exception = text::trim(line);
}

// The root cause of the ERROR entry just read: the class on its last Caused by: line, else on its first exception
// line, else its message.
void levelTally::closeEntry() {
	if(!openError) return;
	std::string cause = "\"" + utf8Text::clipped(openError->message, CAUSE_WIDTH) + "\"";
	for(const std::string& line : {openError->causedBy, openError->exception}) {
		const std::optional<regex::match> match = regex::first(NAME, line);
		if(!match) continue;
		cause = (*match)[1];
		tracedErrors++;
		break;
	}
	causes[cause]++;
	openError.reset();
}

std::string levelTally::causesText() {
	closeEntry();
	long long errors = 0;
	for(const auto& [cause, count] : causes) errors += count;
	if(errors < 2 || tracedErrors == 0) return "";
	orderedMap<std::string, long long> commonest = causes;
	commonest.sort([](const auto& left, const auto& right) { return left.second > right.second; });
	Strings parts;
	for(const auto& [cause, count] : commonest) {
		if(parts.size() == CAUSES_SHOWN) break;
		parts.push_back(std::to_string(count) + " " + cause);
	}
	if(commonest.size() > CAUSES_SHOWN) {
		parts.push_back(quantity::of(commonest.size() - CAUSES_SHOWN, "more cause", "more causes"));
	}
	return "ERROR entries by root cause: " + text::join(", ", parts);
}

long long levelTally::total() const {
	long long entries = 0;
	for(const auto& [level, counted] : levels) entries += counted.count;
	return entries;
}

std::string levelTally::countsText() const {
	Strings counts;
	for(const std::string& level : logLevels::ORDER) {
		if(levels.has(level)) counts.push_back(std::to_string(levels.find(level)->count) + " " + level);
	}
	return text::join(", ", counts);
}

std::string levelTally::countsWithWorstLinesText() const {
	const std::string worst = worstLevel();
	if(worst.empty()) return countsText();
	const levelCount& counted = *levels.find(worst);
	std::string where = " (line " + std::to_string(counted.lastNumber) + ")";
	if(counted.count > 1) {
		std::string time;
		if(!counted.firstTime.empty()) time = " at " + counted.firstTime;
		where = " (first line " + std::to_string(counted.firstNumber) + time + ", last line "
			+ std::to_string(counted.lastNumber) + ")";
	}
	return text::replace(worst, worst + where, countsText());
}

std::string levelTally::worstLevel() const {
	for(const std::string& level : WORST_FIRST) {
		if(levels.has(level)) return level;
	}
	return "";
}

Strings levelTally::lastLineTexts() const {
	Strings texts;
	for(const std::string& level : logLevels::ORDER) {
		const levelCount* counted = levels.find(level);
		if(counted == nullptr) continue;
		std::string where;
		if(counted->lastNumber > 0) where = " (line " + std::to_string(counted->lastNumber) + ")";
		texts.push_back("last " + level + where + ": " + std::string(logLevels::withoutTimestamp(counted->lastLine)));
	}
	return texts;
}
