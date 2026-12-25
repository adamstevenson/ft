#pragma once
#include "text.h"

#include <string>
#include <string_view>

// The level a log line is written at, read from its level field: the first token, or the first after a leading
// timestamp, as app logs, nginx, PHP and Monolog write it, or a JSON or logfmt level key. A level word later in the
// message ("WARN retrying after ERROR [E733]") is text the line quotes, not its level.
class logLevels {
public:
	// In the order a count lists them.
	inline static const Strings ORDER = {"ERROR", "WARN", "INFO", "PHP Fatal", "PHP Warning", "PHP Notice"};
	// A file is a log when most of its first lines are timestamped entries, and at least this many are; fewer
	// entries than that say nothing worth a count.
	static constexpr long long MIN_ENTRIES = 5;

	// '' for a line at none of them.
	static std::string of(std::string_view line);
	// The line from its level field on: what is left once a leading timestamp is cut.
	static std::string_view withoutTimestamp(std::string_view line);
	// The leading timestamp as written, without brackets; '' for a line without one.
	static std::string timestampOf(std::string_view line);
	// Whether a line is a log entry: a timestamp, then a level field.
	static bool isStampedEntry(std::string_view line);
	// Whether most of a file's first lines, stack traces aside, are timestamped log entries.
	static bool looksLikeLog(const Strings& lines);
	// Whether a line starts a log entry: a timestamp or a level field first, or a JSON or logfmt level key. A level that
	// of() does not name, such as DEBUG, starts one too. Any other line (a stack frame, a Caused by:, a wrapped message)
	// belongs to the entry above.
	static bool startsEntry(std::string_view line);
};
