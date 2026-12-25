#include "decimalOrder.h"

#include "text.h"

#include <algorithm>
#include <charconv>
#include <limits>
#include <string>

namespace {
	// Leaves room to add the digits before the point to an exponent of any length.
	constexpr long long MOST_EXPONENT = std::numeric_limits<long long>::max() / 2;

	// The number 0.digits times ten to the power of the magnitude.
	struct decimal {
		bool isNegative = false;
		// Neither end is a zero; none for 0 itself, whose magnitude is below that of any other number.
		std::string digits;
		long long magnitude = std::numeric_limits<long long>::min();
	};

	// The power of ten that what follows the digits stands for: e5, k or M.
	long long exponentIn(std::string_view suffix) {
		suffix = text::trimmed(suffix);
		if(suffix.empty()) return 0;
		if(suffix == "k" || suffix == "K") return 3;
		if(suffix == "M") return 6;
		suffix.remove_prefix(1);
		if(suffix.starts_with('+')) suffix.remove_prefix(1);
		long long exponent = 0;
		const std::from_chars_result read = std::from_chars(suffix.data(), suffix.data() + suffix.size(), exponent);
		if(read.ec == std::errc()) return std::clamp(exponent, -MOST_EXPONENT, MOST_EXPONENT);
		if(suffix.starts_with('-')) return -MOST_EXPONENT;
		return MOST_EXPONENT;
	}

	decimal decimalOf(std::string_view written) {
		written = text::trimmed(written);
		const bool isNegative = written.starts_with('-');
		if(isNegative || written.starts_with('+')) written.remove_prefix(1);
		const std::string_view figures = written.substr(0, written.find_first_not_of("0123456789.,"));
		std::string digits;
		for(const char character : figures) {
			if(character != '.' && character != ',') digits += character;
		}
		const std::size_t leadingZeros = digits.find_first_not_of('0');
		if(leadingZeros == text::npos) return {};
		const std::string_view beforePoint = figures.substr(0, figures.find('.'));
		const long long wholeDigits = static_cast<long long>(beforePoint.size()) - text::countOf(beforePoint, ",");
		const long long magnitude = exponentIn(written.substr(figures.size())) + wholeDigits
			- static_cast<long long>(leadingZeros);
		return {isNegative, digits.substr(leadingZeros, digits.find_last_not_of('0') + 1 - leadingZeros), magnitude};
	}

	int orderOfSizes(const decimal& left, const decimal& right) {
		if(left.magnitude < right.magnitude) return -1;
		if(left.magnitude > right.magnitude) return 1;
		return left.digits.compare(right.digits);
	}
}

int decimalOrder::of(std::string_view left, std::string_view right) {
	const decimal first = decimalOf(left);
	const decimal second = decimalOf(right);
	if(first.isNegative && second.isNegative) return orderOfSizes(second, first);
	if(first.isNegative) return -1;
	if(second.isNegative) return 1;
	return orderOfSizes(first, second);
}
