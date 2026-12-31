#include "exactDecimal.h"

#include "numbers.h"
#include "text.h"

#include <algorithm>
#include <cmath>

namespace {
	constexpr int MOST_DECIMALS = 36;
	// An exponent of more digits is of no number that is held here.
	constexpr std::size_t EXPONENT_DIGITS = 4;
	// Up to here a double without a fraction is written with each of its digits.
	constexpr double WHOLE_TO = 1e15;

	std::string powerOfTen(int exponent) {
		return "1" + std::string(static_cast<std::size_t>(exponent), '0');
	}

	bool isZero(std::string_view written) {
		const std::string_view digits = written.substr(0, written.find_first_of("eE"));
		return text::contains(digits, "0") && digits.find_first_not_of("+-.0") == text::npos;
	}

	// The number after the e, which is left out of the text.
	std::optional<int> takenExponent(std::string_view& written) {
		const std::size_t mark = written.find_first_of("eE");
		if(mark == text::npos) return 0;
		std::string_view exponent = written.substr(mark + 1);
		written = written.substr(0, mark);
		const bool isNegative = exponent.starts_with('-');
		if(isNegative || exponent.starts_with('+')) exponent.remove_prefix(1);
		if(!text::isDigits(exponent) || exponent.size() > EXPONENT_DIGITS) return std::nullopt;
		const int size = static_cast<int>(text::toInteger(exponent));
		if(isNegative) return -size;
		return size;
	}
}

std::optional<exactDecimal> exactDecimal::in(std::string_view written) {
	// Of any form, as .00 and 0e99 are.
	if(isZero(written)) return exactDecimal();
	const std::optional<int> exponent = takenExponent(written);
	if(!exponent) return std::nullopt;
	std::string sign;
	if(written.starts_with('-')) sign = "-";
	if(written.starts_with('-') || written.starts_with('+')) written.remove_prefix(1);
	const std::size_t point = std::min(written.find('.'), written.size());
	std::string_view decimals = written.substr(std::min(point + 1, written.size()));
	decimals = decimals.substr(0, decimals.find_last_not_of('0') + 1);
	std::string wanted = sign + std::string(written.substr(0, point)) + std::string(decimals);
	const int decimalCount = static_cast<int>(decimals.size()) - *exponent;
	if(std::abs(decimalCount) > MOST_DECIMALS) return std::nullopt;
	if(decimalCount < 0) wanted += std::string(static_cast<std::size_t>(-decimalCount), '0');
	const std::optional<longInteger> digits = longInteger::in(wanted);
	if(!digits) return std::nullopt;
	return exactDecimal(*digits, std::max(decimalCount, 0));
}

std::optional<exactDecimal> exactDecimal::of(double value) {
	const bool isWhole = std::fabs(value) < WHOLE_TO && std::trunc(value) == value;
	if(isWhole) return in(std::to_string(static_cast<long long>(value)));
	return in(numbers::exact(value));
}

std::optional<longInteger> exactDecimal::digitsWith(int decimals) const {
	if(decimals == decimalCount) return digits;
	const std::optional<longInteger> scale = longInteger::in(powerOfTen(decimals - decimalCount));
	if(!scale) return std::nullopt;
	return digits.times(*scale);
}

std::optional<exactDecimal> exactDecimal::plus(const exactDecimal& other) const {
	const int decimals = std::max(decimalCount, other.decimalCount);
	const std::optional<longInteger> own = digitsWith(decimals);
	const std::optional<longInteger> added = other.digitsWith(decimals);
	if(!own || !added) return std::nullopt;
	const std::optional<longInteger> sum = own->plus(*added);
	if(!sum) return std::nullopt;
	return exactDecimal(*sum, decimals);
}

std::optional<exactDecimal> exactDecimal::times(const exactDecimal& other) const {
	const std::optional<longInteger> product = digits.times(other.digits);
	if(!product || decimalCount + other.decimalCount > MOST_DECIMALS) return std::nullopt;
	// Read again it has no zeros at its end, which would take the room of digits in a sum.
	return in(exactDecimal(*product, decimalCount + other.decimalCount).text());
}

std::optional<exactDecimal> exactDecimal::rounded(int decimals) const {
	if(decimalCount <= decimals) return *this;
	const int dropped = decimalCount - decimals;
	std::string half = "5" + std::string(static_cast<std::size_t>(dropped) - 1, '0');
	if(digits < longInteger()) half = "-" + half;
	const std::optional<longInteger> added = longInteger::in(half);
	if(!added) return std::nullopt;
	const std::optional<longInteger> beyond = digits.plus(*added);
	if(!beyond) return std::nullopt;
	const std::string written = beyond->text();
	const std::size_t signLength = written.find_first_not_of('-');
	if(written.size() - signLength <= static_cast<std::size_t>(dropped)) return exactDecimal();
	const std::optional<longInteger> kept =
		longInteger::in(written.substr(0, written.size() - static_cast<std::size_t>(dropped)));
	if(!kept) return std::nullopt;
	return exactDecimal(*kept, decimals);
}

std::optional<bool> exactDecimal::isLessThan(const exactDecimal& other) const {
	const int decimals = std::max(decimalCount, other.decimalCount);
	const std::optional<longInteger> own = digitsWith(decimals);
	const std::optional<longInteger> compared = other.digitsWith(decimals);
	if(!own || !compared) return std::nullopt;
	return *own < *compared;
}

std::string exactDecimal::text() const {
	std::string written = digits.text();
	if(decimalCount == 0) return written;
	std::string sign;
	if(written.starts_with('-')) sign = "-";
	written = text::padLeft(written.substr(sign.size()), static_cast<std::size_t>(decimalCount) + 1, '0');
	written.insert(written.size() - static_cast<std::size_t>(decimalCount), ".");
	return sign + text::trimRight(text::trimRight(written, "0"), ".");
}

double exactDecimal::value() const {
	return text::toReal(text());
}
