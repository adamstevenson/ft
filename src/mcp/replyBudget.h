#pragma once
#include "ftResult.h"

#include <vector>

// How long a reply may be. Claude Code replaces one of more than about 45,000 characters with a preview of 2 KB, so a
// call that asked for one large file and five small ones lost all six.
class replyBudget {
public:
	static constexpr std::size_t BYTES = 40000;
	// The least a long one of several results gets: its verdict, a few of its lines and the note on the rest. One with
	// notes of its own gets more, as they are never cut.
	static constexpr std::size_t LEAST_PART = 500;

	// The result itself when its text is no longer than that, else as its tool shortens it, or its first lines.
	static ftResult fitted(const ftResult& result, std::size_t bytes = BYTES);
	// Several results that share the bytes: short ones whole, the long ones their least and equal parts of what is left.
	static std::vector<ftResult> fittedTogether(std::vector<ftResult> results, std::size_t bytes);
	// How many of the results, from the first, fit together with so many bytes to join each: whole, or with their least.
	// A note that several have is counted once, as it is shown once. At least one.
	static std::size_t countFitting(const std::vector<ftResult>& results, std::size_t bytes, std::size_t joining);
	// "only the first 70 of 300 reads fit in one answer; ask for less at a time to see the rest"
	static std::string cutNote(std::size_t shown, std::size_t total, const std::string& unit);
	// Whether a note says that a result was cut to fit, as this one and those of shortenedRead do.
	static bool isCutNote(const std::string& note);
	// The verdict, the notes and as many of the body's first lines as fit, or the start of a first line longer than
	// that, with a note on how much is left out. A verdict longer than the bytes is cut so too, and no body follows it.
	static ftResult firstLines(const ftResult& result, std::size_t bytes);
	// The bytes each of these sizes gets.
	static std::vector<std::size_t> shares(const std::vector<std::size_t>& sizes, std::size_t bytes);
};
