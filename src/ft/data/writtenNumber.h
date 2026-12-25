#pragma once
#include "exactDecimal.h"

#include <optional>
#include <string>
#include <string_view>

// A cell holding a number as people write it: plain (1200), with thousands commas (1,200), or in thousands or
// millions with a k or M suffix (1.2k). Measured: a column mixing the three summed to a twentieth of its total, and
// the run wrote a script of its own to read them. Every condition, sum, mean and statistic reads a number so.
class writtenNumber {
public:
	// From here on a double does not hold every whole number.
	static constexpr double WHOLE_TO = 9007199254740992;

	enum class form { NOT_A_NUMBER, PLAIN, GROUPED, SUFFIXED };

	struct reading {
		form how = form::NOT_A_NUMBER;
		double value = 0;

		bool isNumber() const { return how != form::NOT_A_NUMBER; }
	};

	// A number too large to hold (1e999) is no number.
	static reading of(std::string_view cell);
	// The number of a cell that is written so, to its last digit; nothing for one of too many digits.
	static std::optional<exactDecimal> exact(std::string_view cell, form how);
	// At most two decimals, and none that are zero; a value under 0.1 by its first two digits instead.
	static std::string shown(double value);
};

// The cells written in another form than plain, and those longer than a double holds, for a note on how they were read.
class writtenForms {
public:
	void add(std::string_view cell, const writtenNumber::reading& reading);
	void join(const writtenForms& later);
	// "12 cells written with thousands commas (1,400 read as 1400) and 11 cells written with a k or M suffix (9.95k read
	// as 9950) were read as numbers", '' when every number was written plain. one and many name a cell.
	std::string words(const std::string& one, const std::string& many) const;
	// "2 cells hold whole numbers of more digits than are worked with here (9007199254740993 read as
	// 9007199254740992)", '' for none.
	std::string roundedWords(const std::string& one, const std::string& many) const;

private:
	// The cells written one way, and the first of them.
	struct cellsOfForm {
		long long count = 0;
		std::string example;

		void join(const cellsOfForm& later);
	};

	cellsOfForm grouped;
	cellsOfForm suffixed;
	cellsOfForm rounded;
};
