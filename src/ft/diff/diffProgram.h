#pragma once
#include "text.h"

#include <functional>
#include <string>
#include <string_view>

// A file diff -u reads, under the name its header gives it.
struct diffTarget {
	std::string label;
	std::string path;
};

// The system's diff, which every unified diff comes from.
class diffProgram {
public:
	struct answer {
		// Why there is no diff; '' when there is one.
		std::string problem;
		// '' for two files diff takes for the same.
		std::string output;
	};

	// The options say how it compares: "-u" and the like. With takeOutput the output goes there as it comes, and none
	// of it is kept.
	static answer compare(const diffTarget& left, const diffTarget& right, const Strings& options,
		const std::function<void(std::string_view)>& takeOutput = nullptr);
};
