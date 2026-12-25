#pragma once
#include "argParser.h"
#include "countedFiles.h"
#include "text.h"

#include <functional>
#include <string>
#include <string_view>

// A field stats or tally was given that names a column of a CSV, TSV or JSON Lines file rather than an access-log
// field: the column's cells over the rows where keeps, read as ft_table reads them.
class tableColumnField {
public:
	// Whether field reads a table's column: no where_not beside it (a table condition has no negation of a whole line),
	// and every file a table; a field that also names an access-log field only when every table with a header row has a
	// column of that name.
	static bool named(const flagValues& flags, const Strings& paths, const Strings& logFields);

	// Reads the tables, handing each cell, trimmed, to take. A file without a header row is left out.
	tableColumnField(const countedFiles& given, const flagValues& flags,
		const std::function<void(std::string_view cell)>& take);

	long long cellCount() const { return matched; }
	// "latency_ms from 400 rows of data/requests.csv", or "amount from 57 of 1200 rows of orders.csv (where
	// status=refunded, region=EU)" when where narrowed the rows.
	std::string described() const;
	// What the reading left out, and what the conditions could not judge.
	Strings notes() const;
	// "3 values stood in spaces, which were left out", '' for none: a count of values then holds no two that differ in them.
	std::string spacesWords() const;
	// The noResult when no cell held what was looked for ("numbers in", "values of"), with a clause of the caller's own
	// after it.
	int noResult(const std::string& wanted, const std::string& clause = "") const;

private:
	std::string name;
	long long rows = 0;
	long long matched = 0;
	long long spaced = 0;
	// "orders.csv" or "3 files".
	std::string source;
	// " (where status=refunded)", '' without a condition.
	std::string whereWords;
	// The files that gave no rows: those without a header row, and those a glob passed over only for their letter case.
	Strings filesPassedOver;
	Strings leftOut;
	Strings aboutCells;

	void readTable(const std::string& path, const std::string& calledIn, const Strings& where,
		const std::function<void(std::string_view cell)>& take);
};
