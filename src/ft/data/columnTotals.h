#pragma once
#include "numberTotals.h"
#include "writtenNumber.h"

#include <string>
#include <string_view>

// The numbers of a column added up as they stream past, in the same little space however many there are.
class columnTotals {
public:
	void add(std::string_view cell);
	// A number that lost digits when it was worked out.
	void addRounded(std::string_view cell);

	// empty, text, integer or number.
	std::string type() const;
	// The cells that are not empty, and those of them that are no number.
	long long filledCount() const { return filled; }
	long long textCount() const { return filled - totals.count(); }
	// "min 1, max 9".
	std::string rangeText() const;
	std::string sumText() const { return totals.sumText(); }
	// The mean of the cells that are numbers, '-' when none is.
	std::string meanText() const;
	// The numbers not written plain.
	const writtenForms& forms() const { return numberForms; }
	// Whether the range and the sum are exact.
	bool keepEveryDigit() const { return totals.keepEveryDigit(); }
	double sumError() const { return totals.sumError(); }

private:
	long long filled = 0;
	long long integers = 0;
	numberTotals totals;
	writtenForms numberForms;

	// Counts a trimmed cell and tells how it reads.
	writtenNumber::reading countedReading(std::string_view value);
};
