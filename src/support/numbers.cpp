#include "numbers.h"

#include "text.h"

#include <charconv>
#include <cmath>
#include <cstdlib>

namespace {
	constexpr int SHOWN_DIGITS = 14;
	constexpr int EXACT_DIGITS = 17;
	// Past this a double has no fraction digits left to round.
	constexpr double WHOLE_FROM = 1e15;

	// value = 0.<digits> times ten to the power of point.
	struct decimalDigits {
		std::string digits;
		int point = 0;
	};

	decimalDigits fromScientific(const std::string& scientific) {
		decimalDigits decimal;
		const std::size_t exponentAt = scientific.find('e');
		for(const char character : scientific.substr(0, exponentAt)) {
			if(character != '.') decimal.digits += character;
		}
		decimal.point = std::atoi(scientific.c_str() + exponentAt + 1) + 1;
		decimal.digits = text::trimRight(decimal.digits, "0");
		if(decimal.digits.empty()) decimal.digits = "0";
		return decimal;
	}

	std::string withExponent(const decimalDigits& decimal, char mark) {
		std::string written = decimal.digits.substr(0, 1) + ".";
		if(decimal.digits.size() == 1) written += "0";
		written += decimal.digits.substr(1);
		const int exponent = decimal.point - 1;
		written += mark;
		if(exponent < 0) {
			written += '-';
		} else {
			written += '+';
		}
		return written + std::to_string(std::abs(exponent));
	}

	std::string plain(const decimalDigits& decimal) {
		const int size = static_cast<int>(decimal.digits.size());
		if(decimal.point <= 0) return "0." + std::string(static_cast<std::size_t>(-decimal.point), '0') + decimal.digits;
		if(decimal.point >= size) return decimal.digits + std::string(static_cast<std::size_t>(decimal.point - size), '0');
		const std::size_t whole = static_cast<std::size_t>(decimal.point);
		return decimal.digits.substr(0, whole) + "." + decimal.digits.substr(whole);
	}

	std::string written(double value, const std::string& scientific, int mostDigits, char mark) {
		std::string sign;
		if(std::signbit(value)) sign = "-";
		if(value == 0) return sign + "0";
		const decimalDigits decimal = fromScientific(scientific);
		if(decimal.point < -3 || decimal.point > mostDigits) return sign + withExponent(decimal, mark);
		return sign + plain(decimal);
	}

	std::string special(double value) {
		if(std::isnan(value)) return "NAN";
		if(value < 0) return "-INF";
		return "INF";
	}

	std::string shortestScientific(double value) {
		char buffer[64];
		const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof(buffer),
			value, std::chars_format::scientific);
		return std::string(buffer, result.ptr);
	}
}

double numbers::rounded(double value, int places) {
	if(!std::isfinite(value) || value == 0) return value;
	const double scale = std::pow(10.0, std::abs(places));
	double scaled = std::fabs(value);
	if(places >= 0) {
		scaled *= scale;
	} else {
		scaled /= scale;
	}
	if(scaled >= WHOLE_FROM) return value;
	double whole = std::floor(scaled);
	double half = whole + 0.5;
	if(places >= 0) {
		half /= scale;
	} else {
		half *= scale;
	}
	if(std::fabs(value) >= half) whole += 1;
	double result = whole * scale;
	if(places >= 0) result = whole / scale;
	return std::copysign(result, value);
}

std::string numbers::shown(double value) {
	if(!std::isfinite(value)) return special(value);
	return written(value, text::format("%.*e", SHOWN_DIGITS - 1, std::fabs(value)), SHOWN_DIGITS, 'E');
}

std::string numbers::exact(double value) {
	if(!std::isfinite(value)) return special(value);
	return written(value, shortestScientific(std::fabs(value)), EXACT_DIGITS, 'e');
}

std::string numbers::grouped(double value, int decimals, const std::string& point, const std::string& separator) {
	if(!std::isfinite(value)) return special(value);
	const double exactValue = rounded(value, decimals);
	const std::string digits = text::format("%.*f", decimals, std::fabs(exactValue));
	const std::size_t wholeLength = std::min(digits.find('.'), digits.size());
	std::string grouped;
	for(std::size_t at = 0; at < wholeLength; at++) {
		if(at > 0 && (wholeLength - at) % 3 == 0) grouped += separator;
		grouped += digits[at];
	}
	if(decimals > 0) grouped += point + digits.substr(wholeLength + 1);
	if(exactValue < 0) return "-" + grouped;
	return grouped;
}

std::string numbers::grouped(long long value) {
	std::string digits = std::to_string(value);
	const std::size_t firstDigit = digits.find_first_not_of('-');
	for(std::size_t at = digits.size(); at > firstDigit + 3;) {
		at -= 3;
		digits.insert(at, ",");
	}
	return digits;
}

std::string numbers::roundedText(double value, int places) {
	return shown(rounded(value, places));
}
