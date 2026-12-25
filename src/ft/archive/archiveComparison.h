#pragma once
#include <string>

// ft archive compare: what differs between two archives, member by member, whatever their formats.
class archiveComparison {
public:
	static constexpr long long DEFAULT_LIMIT = 500;

	// The exit code.
	static int emit(const std::string& archive, const std::string& against, long long limit);
};
