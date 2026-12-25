#pragma once
#include "longInteger.h"

#include <optional>
#include <string>
#include <string_view>

// A decimal number of up to 36 digits, to the last one. A double holds 0.1 only nearly, so a sum of a thousand of them
// is not 100. Each function gives nothing for a result of more digits.
class exactDecimal {
public:
	exactDecimal() = default;
	// The number of a text as 12, -0.50, +.5 or 1.5e-3.
	static std::optional<exactDecimal> in(std::string_view written);
	// The decimal a double prints as.
	static std::optional<exactDecimal> of(double value);

	std::optional<exactDecimal> plus(const exactDecimal& other) const;
	std::optional<exactDecimal> times(const exactDecimal& other) const;
	// Halves away from zero.
	std::optional<exactDecimal> rounded(int decimals) const;
	std::optional<bool> isLessThan(const exactDecimal& other) const;
	// Without an exponent, and without zeros at the end of its decimals.
	std::string text() const;
	double value() const;

private:
	// The number is these digits, of which the last ones are decimals.
	longInteger digits;
	int decimalCount = 0;

	exactDecimal(longInteger digits, int decimalCount) : digits(digits), decimalCount(decimalCount) {}
	// The digits of the number written with this many decimals, no fewer than it has.
	std::optional<longInteger> digitsWith(int decimals) const;
};
