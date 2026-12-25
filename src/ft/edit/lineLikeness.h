#pragma once
#include <cstddef>
#include <string_view>

// How alike two lines are, within the time a hint is worth.
class lineLikeness {
public:
	// Every byte of one text is compared with every byte of the other. More than this, about a third of a second, is no
	// wait worth a hint.
	static constexpr std::size_t MOST_COMPARISONS = 67108864;

	static bool isWithinReach(std::string_view one, std::string_view other);
	// Whether so many percent of two lines are the same. Of lines too long to compare, only what they have in common
	// from the start and from the end counts.
	static bool isAtLeast(double percent, std::string_view one, std::string_view other);
};
