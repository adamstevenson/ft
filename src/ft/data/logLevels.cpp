#include "logLevels.h"

#include "orderedMap.h"
#include "regex.h"

#include <algorithm>

namespace {
	// ISO "2026-12-08 22:18:51" (with a T, a fraction or a zone), nginx "2026/12/08 22:18:51", PHP's
	// "[08-Dec-2026 22:18:51 UTC]" and Apache's "[Tue Dec 08 22:18:51.123 2026]", bare or in brackets. PHP writes the
	// zone as it is set (EST, +02:00, America/Port-au-Prince), and before a bracket no word after the time can be the
	// level.
	const std::string TIMESTAMP = "~^\\[?(?:\\d{4}[-/]\\d\\d[-/]\\d\\d[T ]\\d\\d:\\d\\d:\\d\\d"
		"(?:[.,]\\d+)?(?:Z|[+-]\\d\\d:?\\d\\d)?"
		"|\\d\\d-[A-Z][a-z]{2}-\\d{4} \\d\\d:\\d\\d:\\d\\d(?: [\\w+:/-]+(?=\\]))?"
		"|[A-Z][a-z]{2} [A-Z][a-z]{2} +\\d+ \\d\\d:\\d\\d:\\d\\d(?:\\.\\d+)? \\d{4})"
		"(?: UTC| GMT| [A-Za-z]+/[A-Za-z_]+)?\\]?\\s+~";
	// Each level's field where a line's fields start; PHP's own spellings are tried first.
	const orderedMap<std::string, std::string> FIELDS = {
		{"PHP Fatal", "~^(?:PHP )?(?:Fatal|Parse) error:~"},
		{"PHP Warning", "~^(?:PHP )?Warning:~"},
		{"PHP Notice", "~^(?:PHP )?(?:Notice|Deprecated):~"},
		{"ERROR", "~^(?:\\[(?:\\w+:)?(?i:error|err|crit|critical|alert|emerg|fatal)\\]"
			"|(?:[\\w-]+\\.)?(?:ERROR|ERR|CRITICAL|CRIT|FATAL|EMERGENCY|ALERT)\\b)~"},
		{"WARN", "~^(?:\\[(?:\\w+:)?(?i:warn|warning)\\]|(?:[\\w-]+\\.)?WARN(?:ING)?\\b)~"},
		{"INFO", "~^(?:\\[(?:\\w+:)?(?i:info|notice)\\]|(?:[\\w-]+\\.)?INFO\\b)~"},
	};
	// A JSON object names its level as a key, whose quotes no value holds without a backslash before them. A level that
	// is not counted, a number say, leaves the group empty.
	const std::string JSON_OBJECT = "~^\\{\\s*\"~";
	const std::string JSON_LEVEL =
		"~[{,]\\s*\"level\"\\s*:(?:\\s*\"(error|critical|fatal|warn|warning|info)\\b)?~i";
	const std::string QUOTED = "\"[^\"\\\\]*+(?:\\\\.[^\"\\\\]*+)*+\"";
	// Put before the alternatives of a pattern, this keeps them out of a quoted value.
	const std::string PAST_VALUES = "[:=]\\s?" + QUOTED + "(*SKIP)(*FAIL)|";
	// Any other line may name it in logfmt or in a map: level=warn, {level: error}.
	const std::string KEYED = "~" + PAST_VALUES
		+ "(?:^|[\\s{,])\"?level\"?\\s?[:=]\\s?\"?(error|critical|fatal|warn|warning|info)\\b~i";
	const orderedMap<std::string, std::string> KEYED_LEVELS = {{"error", "ERROR"}, {"critical", "ERROR"},
		{"fatal", "ERROR"},
		{"warn", "WARN"}, {"warning", "WARN"}, {"info", "INFO"}};
	// The levels that are not counted, as a field and as a key. In a line that is logfmt throughout, a level key of any
	// value is one.
	const std::string UNCOUNTED_FIELD = "~^(?:\\[(?:\\w+:)?(?i:debug|trace\\d?|verbose)\\]"
		"|(?:[\\w-]+\\.)?(?:DEBUG|TRACE|VERBOSE|NOTICE)\\b)~";
	const std::string UNCOUNTED_KEYED = "~" + PAST_VALUES
		+ "^(?:\\w+=(?:[^\"]*+" + QUOTED + ")*[^\"]*\\s)?level="
		"|(?:^|[\\s{,])\"?level\"?\\s?[:=]\\s?\"?(?:debug|trace|verbose|notice)\\b~i";
	// nginx logs what PHP wrote to stderr as one of its own [error] lines; the PHP level inside says more.
	const std::string FORWARDED_PHP = "~\"PHP message: (PHP [^\"]*)~";
	// A line of a stack trace or exception chain: an indented frame, a Caused by:, a Traceback header, an elided
	// "... 12 more", or the exception's own Class: message line. It continues the entry above it, so it neither
	// counts for nor against a file being a log.
	const std::string TRACE_LINE = "~^(?:\\s|Caused by:|Traceback \\(|\\.\\.\\. \\d+ more"
		"|[\\w$.]*(?:Exception|Error|Throwable|Fault)\\b)~";
	constexpr std::size_t SAMPLE_LINES = 200;
	constexpr double ENTRY_SHARE = 0.6;

	std::string fieldLevel(std::string_view fields) {
		for(const auto& [level, pattern] : FIELDS) {
			if(regex::matches(pattern, fields)) return level;
		}
		return "";
	}

	const std::string& keyPatternFor(std::string_view fields) {
		if(regex::matches(JSON_OBJECT, fields)) return JSON_LEVEL;
		return KEYED;
	}

	std::string keyedLevel(std::string_view fields) {
		std::vector<std::string_view> groups;
		if(!regex::find(keyPatternFor(fields), fields, groups)) return "";
		return KEYED_LEVELS.get(text::lower(groups[1]));
	}

	bool hasUncountedLevel(std::string_view fields) {
		if(regex::matches(JSON_OBJECT, fields)) return regex::matches(JSON_LEVEL, fields);
		return regex::matches(UNCOUNTED_FIELD, fields) || regex::matches(UNCOUNTED_KEYED, fields);
	}
}

std::string logLevels::of(std::string_view line) {
	std::vector<std::string_view> groups;
	if(regex::find(FORWARDED_PHP, line, groups)) {
		const std::string forwarded = fieldLevel(groups[1]);
		if(!forwarded.empty()) return forwarded;
	}
	const std::string_view fields = withoutTimestamp(line);
	const std::string level = fieldLevel(fields);
	if(!level.empty()) return level;
	return keyedLevel(fields);
}

std::string_view logLevels::withoutTimestamp(std::string_view line) {
	std::vector<std::string_view> groups;
	if(regex::find(TIMESTAMP, line, groups)) line.remove_prefix(groups[0].size());
	return line;
}

std::string logLevels::timestampOf(std::string_view line) {
	return std::string(text::trimmed(line.substr(0, line.size() - withoutTimestamp(line).size()), "[] \t"));
}

bool logLevels::isStampedEntry(std::string_view line) {
	const std::string_view fields = withoutTimestamp(line);
	return fields.size() != line.size() && !fieldLevel(fields).empty();
}

bool logLevels::looksLikeLog(const Strings& lines) {
	long long sampled = 0;
	long long entries = 0;
	const std::size_t looked = std::min(lines.size(), SAMPLE_LINES);
	for(std::size_t index = 0; index < looked; index++) {
		if(regex::matches(TRACE_LINE, lines[index]) && !startsEntry(lines[index])) continue;
		sampled++;
		if(isStampedEntry(lines[index])) entries++;
	}
	return entries >= MIN_ENTRIES && static_cast<double>(entries) >= ENTRY_SHARE * static_cast<double>(sampled);
}

bool logLevels::startsEntry(std::string_view line) {
	if(withoutTimestamp(line).size() != line.size()) return true;
	return !fieldLevel(line).empty() || !keyedLevel(line).empty() || hasUncountedLevel(line);
}
