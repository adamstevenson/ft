#include "writtenNumber.h"

#include "numbers.h"
#include "regex.h"
#include "text.h"
#include "wording.h"

#include <cmath>

namespace {
	const std::string GROUPED_SHAPE = "~^-?\\d{1,3}(?:,\\d{3})+(?:\\.\\d+)?$~";
	const std::string SUFFIXED_SHAPE = "~^(-?\\d+(?:\\.\\d+)?)\\s?([kKM])$~";
	constexpr double THOUSAND = 1000;
	constexpr double MILLION = 1000000;
	// Digits kept after scaling, so 9.95k is 9950 and not 9949.999999999998.
	constexpr int SCALED_PRECISION = 6;
	// Nobody writes a longer one with commas or a suffix, and a log line needs no pattern run on it.
	constexpr std::size_t LONGEST_WRITTEN = 40;
	// Smaller values keep two digits, larger ones two decimals.
	constexpr double DECIMALS_FROM = 0.1;
	// From here on a number is a row of digits that nobody reads.
	constexpr double DIGITS_TO = 1e21;

	// Both shapes start so; most cells of a text column do not.
	bool startsLikeNumber(std::string_view cell) {
		return !cell.empty() && cell.size() <= LONGEST_WRITTEN && text::contains("-0123456789", cell.substr(0, 1));
	}

	double scaled(const regex::match& suffixed) {
		double scale = THOUSAND;
		if(suffixed[2] == "M") scale = MILLION;
		return numbers::rounded(text::toReal(suffixed[1]) * scale, SCALED_PRECISION);
	}

	std::string wholeDigits(double value) {
		return text::format("%.0f", std::fabs(value));
	}

	// Whether the cell is a whole number that the value read of it is not to the last digit.
	bool isRounded(std::string_view cell, double value) {
		if(std::fabs(value) < writtenNumber::WHOLE_TO) return false;
		const std::string digits = text::trimLeft(text::replace(",", "", cell), "+-0");
		return text::isDigits(digits) && digits != wholeDigits(value);
	}

	writtenNumber::reading readingOf(std::string_view cell) {
		using form = writtenNumber::form;
		if(text::isNumeric(cell)) return {form::PLAIN, text::toReal(cell)};
		if(!startsLikeNumber(cell)) return {};
		if(regex::matches(GROUPED_SHAPE, cell)) return {form::GROUPED, text::toReal(text::replace(",", "", cell))};
		const std::optional<regex::match> suffixed = regex::first(SUFFIXED_SHAPE, cell);
		if(!suffixed) return {};
		return {form::SUFFIXED, scaled(*suffixed)};
	}
}

writtenNumber::reading writtenNumber::of(std::string_view cell) {
	const reading read = readingOf(cell);
	if(!std::isfinite(read.value)) return {};
	return read;
}

std::optional<exactDecimal> writtenNumber::exact(std::string_view cell, form how) {
	if(how == form::PLAIN) return exactDecimal::in(cell);
	if(how == form::GROUPED) return exactDecimal::in(text::replace(",", "", cell));
	const std::optional<regex::match> suffixed = regex::first(SUFFIXED_SHAPE, cell);
	if(!suffixed) return std::nullopt;
	if((*suffixed)[2] == "M") return exactDecimal::in((*suffixed)[1] + "e6");
	return exactDecimal::in((*suffixed)[1] + "e3");
}

std::string writtenNumber::shown(double value) {
	const double size = std::fabs(value);
	if(size >= DIGITS_TO) return numbers::shown(value);
	if(size >= WHOLE_TO) return text::format("%.0f", value);
	if(size > 0 && size < DECIMALS_FROM) return numbers::shown(text::toReal(text::format("%.1e", value)));
	return text::trimRight(text::trimRight(numbers::grouped(value, 2, ".", ""), "0"), ".");
}

void writtenForms::cellsOfForm::join(const cellsOfForm& later) {
	if(count == 0) example = later.example;
	count += later.count;
}

void writtenForms::add(std::string_view cell, const writtenNumber::reading& reading) {
	if(reading.how == writtenNumber::form::GROUPED) grouped.join({1, std::string(cell)});
	if(reading.how == writtenNumber::form::SUFFIXED) suffixed.join({1, std::string(cell)});
	if(isRounded(cell, reading.value)) rounded.join({1, std::string(cell)});
}

void writtenForms::join(const writtenForms& later) {
	grouped.join(later.grouped);
	suffixed.join(later.suffixed);
	rounded.join(later.rounded);
}

std::string writtenForms::roundedWords(const std::string& one, const std::string& many) const {
	if(rounded.count == 0) return "";
	return quantity::of(rounded.count, one + " holds a whole number", many + " hold whole numbers")
		+ " of more digits than are worked with here (" + rounded.example + " read as "
		+ wholeDigits(writtenNumber::of(rounded.example).value) + ")";
}

std::string writtenForms::words(const std::string& one, const std::string& many) const {
	Strings parts;
	const auto addPart = [&](const cellsOfForm& cells, const std::string& how) {
		if(cells.count == 0) return;
		parts.push_back(quantity::of(cells.count, one, many) + " written " + how + " (" + cells.example + " read as "
			+ writtenNumber::shown(writtenNumber::of(cells.example).value) + ")");
	};
	addPart(grouped, "with thousands commas");
	addPart(suffixed, "with a k or M suffix");
	if(parts.empty()) return "";
	return text::join(" and ", parts) + " were read as numbers";
}
