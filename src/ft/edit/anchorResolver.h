#pragma once
#include "lineHint.h"

#include <optional>
#include <string>
#include <vector>

// Where an anchor is in a text. That it is unique is the caller's part: an ambiguous anchor is an error to fix,
// never a guess to make.
class anchorResolver {
public:
	// The anchor must match near the hint. It narrows where the text may match and never replaces
	// it: one site near that line, or the one on it, wins even when the text repeats elsewhere, so a short anchor and a
	// rough line number do the work of a long anchor built to be unique.
	static std::size_t resolve(const std::string& content, const std::string& search,
		const std::optional<lineHint>& hint);
	// Which of these lines, in order, a hint names: the one on it, else the only one near it, else the only one there is.
	// what is said of them when it is none: "regex /a/ matched".
	static std::size_t pick(const std::vector<long long>& lines, const lineHint& hint, const std::string& what);
};
