#include "doubledBlank.h"

#include "text.h"
#include "wording.h"

#include <algorithm>

namespace {
	// The end of a line and the two blank lines below it.
	constexpr std::string_view TWO_BLANKS = "\n\n\n";
	constexpr std::size_t LINE_CLIP = 40;
	// Two blank lines are the file's own style when one gap in so many has them.
	constexpr long long RARE = 10;

	// Whether two blank lines meet where the second text follows the first, with blank lines between them or none.
	bool isDoubledAt(std::string_view first, std::string_view second, std::string_view between = "") {
		const std::size_t tail = std::min(first.size(), TWO_BLANKS.size() - 1);
		const std::string joined = std::string(first.substr(first.size() - tail)) + std::string(between)
			+ std::string(second.substr(0, TWO_BLANKS.size() - 1));
		return text::contains(joined, TWO_BLANKS);
	}

	// How many times a text has so many line ends in a row, or more.
	long long gapsIn(std::string_view text, std::string_view lineEnds) {
		long long gaps = 0;
		std::size_t place = text.find(lineEnds);
		while(place != text::npos) {
			gaps++;
			place = text.find(lineEnds, std::min(text.find_first_not_of('\n', place), text.size()));
		}
		return gaps;
	}

	// "in a file that had none", '' for a file where two blank lines are nothing rare. Measured: one stray pair in a file
	// of 85 single ones once kept a slip untold.
	std::string rareWords(std::string_view content) {
		const long long doubled = gapsIn(content, TWO_BLANKS);
		if(doubled == 0) return "in a file that had none";
		if(doubled * RARE >= gapsIn(content, TWO_BLANKS.substr(1))) return "";
		return "in a file that nearly everywhere has one";
	}

	std::string lastWrittenLine(std::string_view above) {
		const std::string written = text::trimRight(above);
		return utf8Text::clipped(text::trim(std::string_view(written).substr(written.rfind('\n') + 1)), LINE_CLIP);
	}
}

std::string doubledBlank::words(const textEdit& edit) {
	if(edit.replacement.empty()) return "";
	const std::string_view whole = content;
	const std::string_view before = whole.substr(0, edit.offset);
	const std::string_view after = whole.substr(edit.end());
	const bool isAbove = isDoubledAt(before, edit.replacement);
	const bool isBelow = isDoubledAt(edit.replacement, after);
	const bool isBlank = text::trim(edit.replacement).empty();
	if(!isAbove && !isBelow && !(isBlank && isDoubledAt(before, after, edit.replacement))) return "";
	if(!rareness) rareness = rareWords(original);
	if(rareness->empty()) return "";
	std::string_view above = edit.replacement;
	std::string cause = "ends with a blank line and one already followed the anchor";
	if(isAbove) {
		above = before;
		cause = "starts with a blank line and one already stood above the anchor";
	}
	if(isBlank) {
		above = before;
		cause = "is only blank lines and one already stood beside the anchor";
	}
	return "it leaves two blank lines in a row after '" + lastWrittenLine(above)
		+ "', " + *rareness + ": the replacement " + cause + " — if one was meant, take the other out";
}
