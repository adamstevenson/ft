#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

// The checksum LZ4 frames carry: XXH32 with a seed of 0.
class xxHash32 {
public:
	void add(std::string_view bytes);
	std::uint32_t sum() const;

	static std::uint32_t of(std::string_view bytes);

private:
	std::array<std::uint32_t, 4> lanes = {606290984U, 2246822519U, 0U, 1640531535U};
	// Less than a stripe.
	std::string pending;
	std::uint64_t length = 0;

	void addStripe(const char* stripe);
};
