#include "lineLikeness.h"

#include "text.h"

#include <algorithm>

namespace {
	std::size_t alikeAtEnds(std::string_view one, std::string_view other) {
		const auto [oneParts, otherParts] = std::ranges::mismatch(one, other);
		const std::size_t start = static_cast<std::size_t>(oneParts - one.begin());
		one.remove_prefix(start);
		other.remove_prefix(start);
		const auto end = std::mismatch(one.rbegin(), one.rend(), other.rbegin(), other.rend()).first;
		return start + static_cast<std::size_t>(end - one.rbegin());
	}
}

bool lineLikeness::isWithinReach(std::string_view one, std::string_view other) {
	return one.empty() || other.size() <= MOST_COMPARISONS / one.size();
}

bool lineLikeness::isAtLeast(double percent, std::string_view one, std::string_view other) {
	if(isWithinReach(one, other)) return text::similarPercent(one, other) >= percent;
	const double alike = 2 * static_cast<double>(alikeAtEnds(one, other));
	return alike * 100 >= percent * static_cast<double>(one.size() + other.size());
}
