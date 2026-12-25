#pragma once
#include "literalMisses.h"
#include "text.h"

#include <string>
#include <string_view>
#include <vector>

// The near misses of one pattern: of the whole of it, or of the name in a call name\( and in each side of a |.
// Measured: a search for load\(|store passed over the lines that name load without a bracket, and nothing said so.
class nearMisses {
public:
	// Watches nothing.
	nearMisses() = default;
	// The pattern as given.
	nearMisses(const std::string& pattern, const std::string& modifiers);

	// Whether every line these look at holds the needle.
	bool isOnLinesWith(const std::string& needle) const;
	// The needle these leave a search that looks only at the lines that hold it.
	std::string sharedNeedle(const std::string& needle) const;
	bool holdsLiteral(std::string_view line) const;

	// A line that holds a literal, and whether the pattern matches it.
	void note(std::string_view line, const linePlace& place, bool isMatched);
	// As literalMisses::join() does.
	void join(const nearMisses& later, long long linesBefore);

	// literalMisses::words(), or for names "3 more lines hold "load" but not load\(, e.g. src/tasks.php:4
	// "...", 2 lines hold ...; widen the pattern to take them"; '' when none matter.
	std::string words(long long matched) const;

private:
	struct side {
		std::string pattern;
		literalMisses misses;
		// The lines that hold its literal and that the whole pattern matches.
		long long matched = 0;
	};

	// Whether the longest literal of the whole pattern is watched, not the names in it.
	bool isWhole = true;
	std::vector<side> sides;
};
