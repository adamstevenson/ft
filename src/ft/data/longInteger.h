#pragma once
#include <compare>
#include <optional>
#include <string>
#include <string_view>

// A whole number of up to 36 digits, to the last one.
class longInteger {
public:
	longInteger() = default;
	// Nothing for a longer one, and for any text but digits after an optional minus sign.
	static std::optional<longInteger> in(std::string_view written);

	// Nothing for a sum or a product of more digits.
	std::optional<longInteger> plus(const longInteger& other) const;
	std::optional<longInteger> times(const longInteger& other) const;
	std::string text() const;
	auto operator<=>(const longInteger& other) const = default;

private:
	// The last 18 digits, and those before them. Neither has the other's opposite sign.
	long long high = 0;
	long long low = 0;

	longInteger(long long high, long long low) : high(high), low(low) {}
};
