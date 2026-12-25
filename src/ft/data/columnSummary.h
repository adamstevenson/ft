#pragma once
#include "columnTotals.h"
#include "valueCounts.h"

#include <string>
#include <string_view>

// One column's values summed up as they stream past: emptiness, distinct values, numeric range.
class columnSummary {
public:
	void add(std::string_view cell);

	// empty, text, integer or number.
	std::string type() const { return totals.type(); }
	long long emptyCount() const { return empty; }
	std::string distinctText() const;
	// "min 1, max 9, mean 4.5, sum 45" for numbers, else the most frequent values with their counts.
	std::string valuesText() const;
	const columnTotals& numbers() const { return totals; }

private:
	columnTotals totals;
	long long empty = 0;
	valueCounts counts;
	bool overflowed = false;

	void countValue(std::string_view value);
};
