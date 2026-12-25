#pragma once
#include "argParser.h"
#include "lineFilter.h"
#include "text.h"

#include <string>
#include <string_view>

// One access-log field over the lines a lineFilter keeps, for tally and stats, with the counts of the access-log
// lines and of the kept ones for the verdict.
class accessLogField {
public:
	// field names an access-log field read in place of pattern: one of those allowed. A where or where_not beside it
	// that starts as a condition on a log field has to be one.
	static void requireValid(const flagValues& flags, const Strings& allowed);

	accessLogField(const std::string& field, const lineFilter& filter)
		: place(accessLogLine::placeOf(field)), filter(filter) {}

	// Counts one line; its fields when the filter keeps it and it has the field, else nullptr.
	const accessLogFields* read(std::string_view line);
	// Takes in the counts of other lines of the same source.
	void join(const accessLogField& other);

	// "395 access-log lines", or "14 of 395 access-log lines (where status>=500)".
	std::string linesWords() const;
	// The noResult sentence when no line read is an access-log line; '' when one is.
	std::string noLogLinesSentence() const;
	// A note on the lines passed over for not being access-log lines; none when every line is one.
	Strings notes() const;
	// The lines PCRE gave up on.
	long long uncheckedCount() const { return uncheckedLines; }

private:
	accessLogFields::place place;
	const lineFilter& filter;
	long long readLines = 0;
	long long logLines = 0;
	long long keptLines = 0;
	long long uncheckedLines = 0;
};
