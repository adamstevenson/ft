#pragma once
#include <string>

// The line that separates the sections of a batch must not occur in their content.
class boundaryRule {
public:
	static constexpr std::size_t MINIMUM_LENGTH = 16;

	static void require(const std::string& boundary);
	// A boundary to use, new each time.
	static std::string suggest();
};
