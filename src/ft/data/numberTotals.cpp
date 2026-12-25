#include "numberTotals.h"

#include "numbers.h"
#include "text.h"

#include <cmath>

namespace {
	// How far a number may be off once it is rounded to a double, as a part of it.
	constexpr double ROUNDING = std::numeric_limits<double>::epsilon();

	// Rounded to the digits that an error so large leaves sure.
	double withoutUnsureDigits(double value, double error) {
		if(value == 0 || error == 0 || !std::isfinite(value)) return value;
		const double places = std::floor(std::log10(std::fabs(value))) - std::ceil(std::log10(error));
		if(places < 0) return 0;
		if(places >= std::numeric_limits<double>::digits10) return value;
		return text::toReal(text::format("%.*e", static_cast<int>(places), value));
	}

	// Two doubles tell numbers apart unless they are alike; then the digits do, where both are held.
	bool isLess(const numberTotals::total& left, const numberTotals::total& right) {
		if(left.nearly != right.nearly || !left.exact || !right.exact) return left.nearly < right.nearly;
		return left.exact->isLessThan(*right.exact).value_or(false);
	}

	// A total as a double, taken from its digits where it has them: added up as doubles its numbers are further off.
	numberTotals::total nearlyOf(const numberTotals::total& total) {
		if(total.exact) return numberTotals::total::rounded(total.exact->value());
		return total;
	}

	numberTotals::total sumOf(const numberTotals::total& left, const numberTotals::total& right) {
		if(left.exact && right.exact) {
			if(const std::optional<exactDecimal> exact = left.exact->plus(*right.exact)) {
				return {left.nearly + right.nearly, exact};
			}
		}
		const numberTotals::total first = nearlyOf(left);
		const numberTotals::total second = nearlyOf(right);
		const double sum = first.nearly + second.nearly;
		return {sum, std::nullopt, first.error + second.error + std::fabs(sum) * ROUNDING};
	}
}

numberTotals::total numberTotals::total::rounded(double value) {
	return {value, std::nullopt, std::fabs(value) * ROUNDING};
}

std::string numberTotals::total::text() const {
	if(exact) return exact->text();
	const double sure = value();
	// A number of -0.00 is one too.
	if(sure == 0) return "0";
	return numbers::shown(sure);
}

double numberTotals::total::value() const {
	if(exact) return exact->value();
	return withoutUnsureDigits(nearly, error);
}

void numberTotals::add(std::string_view written, const writtenNumber::reading& read) {
	total number = {read.value, writtenNumber::exact(written, read.how)};
	if(!number.exact) number = total::rounded(read.value);
	take(number, number, number);
	numbers++;
}

void numberTotals::add(double value) {
	total number = {value, exactDecimal::of(value)};
	if(!number.exact) number = total::rounded(value);
	take(number, number, number);
	numbers++;
}

void numberTotals::addRounded(double value) {
	const total number = total::rounded(value);
	take(number, number, number);
	numbers++;
}

double numberTotals::mean() const {
	const double count = static_cast<double>(numbers);
	if(sum.exact) return sum.exact->value() / count;
	return withoutUnsureDigits(sum.nearly / count, sum.error / count);
}

double numberTotals::sumError() const {
	if(!std::isfinite(sum.nearly) || !std::isfinite(sum.error)) return 0;
	return sum.error;
}

std::string numberTotals::sumErrorWords(double error) {
	return "the sum is not exact, as its numbers take more than 36 digits; it may be off by about "
		+ numbers::shown(text::toReal(text::format("%.0e", error)));
}

void numberTotals::join(const numberTotals& later) {
	take(later.least, later.most, later.sum);
	numbers += later.numbers;
}

void numberTotals::take(const total& smallest, const total& largest, const total& added) {
	if(isLess(smallest, least)) least = smallest;
	if(isLess(most, largest)) most = largest;
	sum = sumOf(sum, added);
}

std::optional<numberTotals::total> numberTotals::named(const std::string& name) const {
	if(name == "min") return least;
	if(name == "max") return most;
	if(name == "sum") return sum;
	return std::nullopt;
}
