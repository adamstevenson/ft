#pragma once
#include "exactDecimal.h"
#include "writtenNumber.h"

#include <limits>
#include <optional>
#include <string>
#include <string_view>

// The least, the largest and the sum of numbers as they stream past, to the last digit written while exactDecimal holds
// them, in the same little space however many there are.
class numberTotals {
public:
	struct total {
		double nearly = 0;
		std::optional<exactDecimal> exact = std::nullopt;
		// How far nearly may be off where exact is missing.
		double error = 0;

		// One that holds no more digits than a double.
		static total rounded(double value);
		// No digit that is not sure, so 0 for a number smaller than its error.
		std::string text() const;
		double value() const;
	};

	// A number, and how it is written.
	void add(std::string_view written, const writtenNumber::reading& read);
	// A number that was worked out, and one that lost digits then.
	void add(double value);
	void addRounded(double value);
	void join(const numberTotals& later);

	long long count() const { return numbers; }
	std::string leastText() const { return least.text(); }
	std::string mostText() const { return most.text(); }
	std::string sumText() const { return sum.text(); }
	double mean() const;
	// How far off the sum may be, 0 for an exact one and for one past the largest double.
	double sumError() const;
	static std::string sumErrorWords(double error);
	// The one called min, max or sum; nothing for another name.
	std::optional<total> named(const std::string& name) const;
	// Whether none of them lost a digit.
	bool keepEveryDigit() const { return least.exact && most.exact && sum.exact; }

private:
	long long numbers = 0;
	total least = {std::numeric_limits<double>::infinity()};
	total most = {-std::numeric_limits<double>::infinity()};
	total sum = {0, exactDecimal()};

	// Numbers with this range and this sum.
	void take(const total& smallest, const total& largest, const total& added);
};
