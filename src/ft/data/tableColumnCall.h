#pragma once
#include "argParser.h"
#include "text.h"

#include <string>

// The ft_table call that reads a CSV or TSV column which stats or tally was asked for, written with the caller's own
// file. A field names its column, and the call works as it stands; a pattern names none, so the call holds
// placeholders for the caller to fill in from the header ft_table prints.
class tableColumnCall {
public:
	// The call over the first of the paths that is a table; '' when none is.
	static std::string forField(const Strings& paths, const std::string& field,
		const flagValues& flags, const Strings& wanted);
	// The stats call over a table for a pattern that was fitted to its raw text.
	static std::string forPattern(const std::string& path, const Strings& wanted);
	// The tally call over a table: ft_table counts the rows holding each value of a column with by.
	static std::string forTally(const std::string& path);
	// The tally of the field's values over a table, with the caller's where.
	static std::string forColumnTally(const std::string& path, const std::string& field, const flagValues& flags);

	// A .csv or .tsv file, compressed or not, by its name.
	static bool isTableName(const std::string& path);
	// A .csv or .tsv file, or any file whose header row (a JSON Lines file's keys) names the field.
	static bool isTable(const std::string& path, const std::string& field);
	// Whether a table's header names the field, in any case.
	static bool hasColumn(const std::string& path, const std::string& field);
};
