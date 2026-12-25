#pragma once
#include "tableRows.h"
#include "whereGrammar.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

using Columns = std::vector<std::size_t>;

// Which rows of a table are read: its columns by the names a caller gives them, and the conditions a row must meet.
class tableQuery {
public:
	// What a pass over the rows counted beside those it handed on.
	struct counts {
		long long rows = 0;
		long long matched = 0;
		// Rows with a field count other than the header's.
		long long ragged = 0;
		long long firstRagged = 0;
		// Rows that repeat the header, as files joined end to end carry, which no other count includes.
		long long headers = 0;
		long long firstHeader = 0;
		// What the counts leave out: rows repeating the header, and what the reader could not read as a row.
		Strings notes;
		// The cells the conditions could not judge, and those that hold the number asked for written otherwise.
		Strings aboutCells;
	};

	// A line joining conditions ("status=refunded,region=EU", "a==1 && b==2") splits as whereGrammar reads it, a comma
	// or "and" only between conditions on columns the file has, so "note=a, b" keeps its comma. file names the file in
	// the refusal of a column it lacks, for a call that reads several.
	tableQuery(const Strings& header, const Strings& conditionLines, const std::string& file = "");

	// Each condition as its text.
	const Strings& conditions() const { return texts; }
	// " (where status=refunded, region=EU)", '' without a condition.
	std::string words() const;
	bool filters() const { return !tests.empty(); }

	// Every row read once, those that meet every condition handed to take.
	counts eachMatch(tableRows& rows, const std::function<void(tableRow&)>& take) const;

	// A column by its name, its 1-based number, or its name in any case; nothing when the header has none such.
	static std::optional<std::size_t> columnIn(const Strings& header, const std::string& wanted);
	// The same column, refused when the header has none such.
	static std::size_t column(const std::string& wanted, const Strings& header, const std::string& file = "");
	// The columns a comma-separated list names, in its order.
	static Columns columnsNamed(const std::string& list, const Strings& header);

private:
	struct test {
		std::size_t column;
		whereGrammar::condition condition;
	};
	Strings header;
	Strings texts;
	std::vector<test> tests;

	// The cells to be noted are counted in noted, which has a count for each condition.
	bool passes(const tableRow& row, std::vector<notedCells>& noted) const;
};
