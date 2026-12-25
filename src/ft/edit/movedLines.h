#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Unchanged lines an edit carries to the other side of lines it keeps: a replace whose anchor spans two methods may
// type one of them again on the other side of its neighbour, and nothing else in the answer shows it. Lines are
// compared less their indentation, so a block indented anew moves nothing.
class movedLines {
public:
	// "moved 4 unchanged lines (public function itemCount() …) from below public function calcTotal() to above it":
	// the first run of lines the new text holds on the other side of lines it keeps from the old one, with the
	// outermost of those lines; '' when there is none.
	static std::string words(std::string_view before, std::string_view after);

private:
	// A line that is not blank, trimmed, and how far it was indented.
	struct textLine {
		std::string text;
		std::size_t indent;
	};

	struct movedRun {
		std::size_t oldStart;
		std::size_t newStart;
		std::size_t length;
	};

	std::vector<textLine> oldLines;
	std::vector<textLine> newLines;
	// For each line, the line of the other side it is kept as.
	std::vector<std::optional<std::size_t>> newOfOld;
	std::vector<std::optional<std::size_t>> oldOfNew;

	movedLines(std::string_view before, std::string_view after);
	static std::vector<textLine> linesOf(std::string_view text);
	bool isWorthComparing() const;
	void keepCommonOrder();
	std::optional<movedRun> firstRun() const;
	std::size_t runLength(std::size_t oldStart, std::size_t newStart) const;
	std::string runWords(const movedRun& run) const;
	std::string outermost(const std::vector<std::size_t>& crossed) const;
};
