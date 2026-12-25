#include "longInteger.h"

#include "text.h"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace {
	constexpr std::size_t DIGITS_OF_HALF = 18;
	// The first number of more digits.
	constexpr long long HALF_LIMIT = 1000000000000000000;
	// Products are taken nine digits at a time, so that each fits.
	constexpr std::size_t PART_COUNT = 4;
	constexpr unsigned long long PART_LIMIT = 1000000000;

	using Parts = std::array<unsigned long long, PART_COUNT>;

	long long valueOf(std::string_view digits) {
		long long value = 0;
		for(const char digit : digits) value = value * 10 + (digit - '0');
		return value;
	}

	// The last nine digits first.
	Parts partsOf(long long high, long long low) {
		const unsigned long long first = static_cast<unsigned long long>(std::llabs(high));
		const unsigned long long last = static_cast<unsigned long long>(std::llabs(low));
		return {last % PART_LIMIT, last / PART_LIMIT, first % PART_LIMIT, first / PART_LIMIT};
	}

	std::optional<Parts> productOf(const Parts& left, const Parts& right) {
		std::array<unsigned long long, 2 * PART_COUNT> product = {};
		for(std::size_t row = 0; row < PART_COUNT; row++) {
			unsigned long long carried = 0;
			for(std::size_t column = 0; column < PART_COUNT; column++) {
				const unsigned long long part = product[row + column] + left[row] * right[column] + carried;
				product[row + column] = part % PART_LIMIT;
				carried = part / PART_LIMIT;
			}
			product[row + PART_COUNT] = carried;
		}
		for(std::size_t index = PART_COUNT; index < product.size(); index++) {
			if(product[index] != 0) return std::nullopt;
		}
		return Parts{product[0], product[1], product[2], product[3]};
	}
}

std::optional<longInteger> longInteger::in(std::string_view written) {
	const bool isNegative = written.starts_with('-');
	if(isNegative) written.remove_prefix(1);
	if(!text::isDigits(written)) return std::nullopt;
	written.remove_prefix(std::min(written.find_first_not_of('0'), written.size()));
	if(written.size() > 2 * DIGITS_OF_HALF) return std::nullopt;
	const std::size_t split = written.size() - std::min(written.size(), DIGITS_OF_HALF);
	const long long first = valueOf(written.substr(0, split));
	const long long last = valueOf(written.substr(split));
	if(isNegative) return longInteger(-first, -last);
	return longInteger(first, last);
}

std::optional<longInteger> longInteger::plus(const longInteger& other) const {
	const long long last = low + other.low;
	longInteger sum(high + other.high + last / HALF_LIMIT, last % HALF_LIMIT);
	if(sum.high > 0 && sum.low < 0) {
		sum.high--;
		sum.low += HALF_LIMIT;
	} else if(sum.high < 0 && sum.low > 0) {
		sum.high++;
		sum.low -= HALF_LIMIT;
	}
	if(std::llabs(sum.high) >= HALF_LIMIT) return std::nullopt;
	return sum;
}

std::optional<longInteger> longInteger::times(const longInteger& other) const {
	const std::optional<Parts> product = productOf(partsOf(high, low), partsOf(other.high, other.low));
	if(!product) return std::nullopt;
	const long long last = static_cast<long long>((*product)[1] * PART_LIMIT + (*product)[0]);
	const long long first = static_cast<long long>((*product)[3] * PART_LIMIT + (*product)[2]);
	if((*this < longInteger()) != (other < longInteger())) return longInteger(-first, -last);
	return longInteger(first, last);
}

std::string longInteger::text() const {
	if(high == 0) return std::to_string(low);
	return std::to_string(high) + text::padLeft(std::to_string(std::llabs(low)), DIGITS_OF_HALF, '0');
}
