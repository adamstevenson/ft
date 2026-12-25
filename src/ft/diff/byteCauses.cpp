#include "byteCauses.h"

#include "encoding.h"
#include "lineBreaks.h"
#include "wording.h"

#include <algorithm>
#include <vector>

namespace {
	constexpr std::string_view INDENT = " \t";
	constexpr std::size_t LINES_NAMED = 5;

	using lineViews = std::vector<std::string_view>;

	std::string normalised(std::string_view bytes) {
		return text::replace("\r\n", "\n", encoding::withoutMark(bytes));
	}

	std::size_t finalNewlines(std::string_view text) {
		return text.size() - (text.find_last_not_of('\n') + 1);
	}

	// The lines, less the newlines at the end.
	lineViews linesOf(std::string_view text) {
		text.remove_suffix(finalNewlines(text));
		lineViews lines;
		while(true) {
			const std::size_t newline = text.find('\n');
			lines.push_back(text.substr(0, newline));
			if(newline == text::npos) return lines;
			text.remove_prefix(newline + 1);
		}
	}

	std::string_view indentOf(std::string_view line) {
		return line.substr(0, text::leadingRun(line, INDENT));
	}

	std::string_view trailingSpaceOf(std::string_view line) {
		return line.substr(line.find_last_not_of(INDENT) + 1);
	}

	std::string_view textOf(std::string_view line) {
		line.remove_suffix(trailingSpaceOf(line).size());
		line.remove_prefix(indentOf(line).size());
		return line;
	}

	bool readTheSame(const lineViews& left, const lineViews& right) {
		return std::equal(left.begin(), left.end(), right.begin(), right.end(),
			[](std::string_view leftLine, std::string_view rightLine) { return textOf(leftLine) == textOf(rightLine); });
	}

	// A blank line has no indentation, only trailing whitespace.
	bool areIndentedAlike(std::string_view left, std::string_view right) {
		return textOf(left).empty() || indentOf(left) == indentOf(right);
	}

	std::string endingOf(const std::string& bytes) {
		const lineBreaks breaks = lineBreaks::in(bytes);
		if(breaks.crlf() == 0) return "LF";
		if(breaks.lf() == 0) return "CRLF";
		return "mixed (" + std::to_string(breaks.crlf()) + " CRLF, " + std::to_string(breaks.lf()) + " LF)";
	}

	std::string bomCause(const std::string& leftLabel, const std::string& left, const std::string& rightLabel,
			const std::string& right) {
		const bool leftHas = text::startsWith(left, encoding::BYTE_ORDER_MARK);
		if(leftHas == text::startsWith(right, encoding::BYTE_ORDER_MARK)) return "";
		if(leftHas) return "BOM: " + leftLabel + " starts with a UTF-8 BOM, " + rightLabel + " does not";
		return "BOM: " + rightLabel + " starts with a UTF-8 BOM, " + leftLabel + " does not";
	}

	std::string finalNewlineCause(const std::string& leftLabel, std::size_t left, const std::string& rightLabel,
			std::size_t right) {
		if(left == right) return "";
		if(left == 0) return "final newline: " + leftLabel + " has none, " + rightLabel + " has one";
		if(right == 0) return "final newline: " + rightLabel + " has none, " + leftLabel + " has one";
		return "blank lines at the end: " + leftLabel + " " + std::to_string(left - 1) + ", "
			+ rightLabel + " " + std::to_string(right - 1);
	}

	// "trailing whitespace on 7 lines (1, 2, 5, 6, 9, …)", '' for no lines.
	std::string onLines(const std::string& cause, const Strings& numbers) {
		if(numbers.empty()) return "";
		const Strings named(numbers.begin(), numbers.begin()
			+ static_cast<std::ptrdiff_t>(std::min(numbers.size(), LINES_NAMED)));
		std::string listed = text::join(", ", named);
		if(numbers.size() > LINES_NAMED) listed += ", …";
		return cause + " " + quantity::of(numbers.size(), "line", "lines") + " (" + listed + ")";
	}

	// Lines that differ only around their text: in trailing whitespace, or in indentation, where a tab on one side
	// and spaces on the other is named apart from a different width.
	Strings causesByLine(const lineViews& leftLines, const lineViews& rightLines) {
		Strings trailing;
		Strings tabs;
		Strings widths;
		for(std::size_t index = 0; index < leftLines.size(); index++) {
			const std::string_view left = leftLines[index];
			const std::string_view right = rightLines[index];
			if(left == right) continue;
			const std::string number = std::to_string(index + 1);
			if(trailingSpaceOf(left) != trailingSpaceOf(right)) trailing.push_back(number);
			if(areIndentedAlike(left, right)) continue;
			const bool hasTabsOnOneSide = text::contains(indentOf(left), "\t") != text::contains(indentOf(right), "\t");
			if(hasTabsOnOneSide) {
				tabs.push_back(number);
			} else {
				widths.push_back(number);
			}
		}
		return {onLines("trailing whitespace on", trailing), onLines("tabs vs spaces in the indentation of", tabs),
			onLines("indentation width on", widths)};
	}

	// For two texts with as many breaks of each kind: the lines that end in a CRLF on one side and a LF on the other.
	std::string swappedEndings(const std::string& left, const std::string& right) {
		const lineViews leftLines = linesOf(left);
		const lineViews rightLines = linesOf(right);
		const std::size_t count = std::min(leftLines.size(), rightLines.size());
		Strings numbers;
		for(std::size_t index = 0; index < count; index++) {
			const bool isCrlf = text::endsWith(leftLines[index], "\r");
			if(isCrlf != text::endsWith(rightLines[index], "\r")) numbers.push_back(std::to_string(index + 1));
		}
		return onLines("CRLF vs LF at the end of", numbers);
	}

	Strings withoutEmpty(Strings causes) {
		std::erase(causes, "");
		return causes;
	}
}

byteCauses::byteCauses(const std::string& leftLabel, const std::string& left, const std::string& rightLabel,
		const std::string& right) {
	const std::string leftText = normalised(left);
	const std::string rightText = normalised(right);
	const std::string leftEnding = endingOf(left);
	const std::string rightEnding = endingOf(right);
	hasOtherEndings = leftEnding != rightEnding;
	std::string endingCause;
	const bool haveEndings = lineBreaks::in(left).total() > 0 && lineBreaks::in(right).total() > 0;
	if(hasOtherEndings && haveEndings) {
		endingCause = "line endings: " + leftLabel + " " + leftEnding + ", " + rightLabel + " " + rightEnding;
	}
	fileCauses = withoutEmpty({bomCause(leftLabel, left, rightLabel, right), endingCause,
		finalNewlineCause(leftLabel, finalNewlines(leftText), rightLabel, finalNewlines(rightText))});
	const lineViews leftLines = linesOf(leftText);
	const lineViews rightLines = linesOf(rightText);
	isSameText = readTheSame(leftLines, rightLines);
	if(!isSameText) return;
	hasOtherIndentation = !std::equal(leftLines.begin(), leftLines.end(), rightLines.begin(), areIndentedAlike);
	lineCauses = causesByLine(leftLines, rightLines);
	if(!hasOtherEndings) lineCauses.push_back(swappedEndings(left, right));
	lineCauses = withoutEmpty(lineCauses);
}

Strings byteCauses::all() const {
	Strings causes = fileCauses;
	causes.insert(causes.end(), lineCauses.begin(), lineCauses.end());
	return causes;
}
