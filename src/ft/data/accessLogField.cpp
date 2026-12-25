#include "accessLogField.h"

#include "fail.h"
#include "wording.h"

void accessLogField::requireValid(const flagValues& flags, const Strings& allowed) {
	if(!flags.has("--field")) return;
	const std::string field = flags.text("--field");
	if(!text::isOneOf(field, allowed)) fail("field takes " + text::join(", ", allowed) + ", not '" + field + "'");
	for(const char* flag : {"--where", "--where-not"}) {
		const std::string problem = accessLogConditions::problemIn(flags.text(flag));
		if(!problem.empty()) fail(problem);
	}
}

const accessLogFields* accessLogField::read(std::string_view line) {
	readLines++;
	const accessLogFields* fields = accessLogLine::fieldsOf(line);
	if(fields == nullptr) return nullptr;
	logLines++;
	const lineFilter::verdict verdict = filter.judged(line);
	if(verdict == lineFilter::verdict::UNCHECKED) uncheckedLines++;
	if(verdict != lineFilter::verdict::KEPT) return nullptr;
	keptLines++;
	if(!fields->has(place)) return nullptr;
	return fields;
}

void accessLogField::join(const accessLogField& other) {
	readLines += other.readLines;
	logLines += other.logLines;
	keptLines += other.keptLines;
	uncheckedLines += other.uncheckedLines;
}

std::string accessLogField::linesWords() const {
	return filter.linesWords(keptLines, logLines, "access-log line");
}

std::string accessLogField::noLogLinesSentence() const {
	if(logLines > 0) return "";
	return "no access-log lines in " + quantity::of(readLines, "line", "lines")
		+ "; field reads the Common and Combined Log Formats";
}

Strings accessLogField::notes() const {
	const long long others = readLines - logLines;
	if(others == 0 || logLines == 0) return {};
	return {"skipped " + quantity::of(others, "line", "lines") + " not in an access-log format"};
}
