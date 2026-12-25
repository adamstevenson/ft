#include "lineParting.h"

#include "encoding.h"
#include "lookAlikes.h"
#include "text.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr std::size_t SHOWN = 16;
	constexpr std::size_t LONGEST_QUOTED = 400;
	// How many bytes are compared, in all, to find where in a line another one starts: a line of one character over and
	// over fits itself at each place, for a long time each.
	constexpr std::size_t MOST_COMPARED = 8388608;
	constexpr std::string_view BLANKS = " \t";
	// An anchor is taken for a part of the line from where this much of its start stands.
	constexpr std::size_t LEAST_ALIKE = 3;

	// How far two texts are the same from their start.
	std::size_t alikeLength(std::string_view one, std::string_view other) {
		return static_cast<std::size_t>(std::ranges::mismatch(one, other).in1 - one.begin());
	}

	// The file's line from the place where the anchor's line fits it longest.
	std::string_view fromAnchorStart(std::string_view anchorLine, std::string_view fileLine) {
		if(anchorLine.empty()) return fileLine;
		std::string_view closest = fileLine;
		std::size_t longest = std::max(lookAlikes::alike(anchorLine, fileLine).anchorEnd, LEAST_ALIKE - 1);
		std::size_t place = fileLine.find(anchorLine[0], 1);
		std::size_t compared = 0;
		while(place != text::npos && compared <= MOST_COMPARED) {
			const std::size_t length = lookAlikes::alike(anchorLine, fileLine.substr(place)).anchorEnd;
			compared += length;
			if(length > longest) {
				longest = length;
				closest = fileLine.substr(place);
			}
			place = fileLine.find(anchorLine[0], place + 1);
		}
		return closest;
	}

	std::string_view blanksFrom(std::string_view line, std::size_t at) {
		const std::string_view rest = line.substr(at);
		return rest.substr(0, text::leadingRun(rest, BLANKS));
	}

	// Measured: Haiku 4.5 sent one anchor with a space too many sixteen times, shown the difference each time.
	std::string spacingWords(std::string_view anchorLine, std::string_view fileLine, std::size_t at) {
		const std::string_view anchorBlanks = blanksFrom(anchorLine, at);
		const std::string_view fileBlanks = blanksFrom(fileLine, at);
		if(anchorBlanks == fileBlanks) return "";
		const std::string_view anchorRest = anchorLine.substr(at + anchorBlanks.size());
		const std::string_view fileRest = fileLine.substr(at + fileBlanks.size());
		if(anchorRest.substr(0, 1) != fileRest.substr(0, 1)) return "";
		const std::string anchorHas = "; the anchor has " + lineParting::blankWords(anchorBlanks) + " there ";
		if(fileBlanks.empty()) return anchorHas + "that the file has not: take that out";
		const std::string fileHas = "the file has " + lineParting::blankWords(fileBlanks);
		if(anchorBlanks.empty()) return "; " + fileHas + " there that the anchor has not: put that in";
		return anchorHas + "where " + fileHas;
	}

	std::string shownFrom(std::string_view line, std::size_t at) {
		if(at >= line.size()) return "the end of the line";
		return "'" + utf8Text::clipped(std::string(line.substr(at)), SHOWN) + "'";
	}

	// Whether both lines go on alike once the first line's backslashes from here on are passed over.
	bool hasMoreBackslashes(std::string_view line, std::string_view other, std::size_t at) {
		const std::size_t next = line.find_first_not_of('\\', at);
		return next != at && next != text::npos && at < other.size() && line[next] == other[at];
	}

	// How many backslashes in a row there are around an offset.
	std::size_t backslashesAt(std::string_view line, std::size_t at) {
		const std::size_t end = std::min(line.find_first_not_of('\\', at), line.size());
		std::size_t start = at;
		while(start > 0 && line[start - 1] == '\\') start--;
		return end - start;
	}

	// Measured: Haiku 4.5 sent one anchor with \" for " seven times, shown the difference each time but not its cause, and
	// three models counted a row of backslashes wrong again when told only that there was one too many.
	std::string escapingWords(std::string_view anchorLine, std::string_view fileLine, std::size_t at) {
		const bool anchorHasMore = hasMoreBackslashes(anchorLine, fileLine, at);
		if(!anchorHasMore && !hasMoreBackslashes(fileLine, anchorLine, at)) return "";
		const std::size_t inAnchor = backslashesAt(anchorLine, at);
		const std::size_t inFile = backslashesAt(fileLine, at);
		if(std::max(inAnchor, inFile) > 1) {
			return "; the file has " + quantity::of(inFile, "backslash", "backslashes") + " there, "
				+ std::to_string(inFile * 2) + " in the JSON; the anchor has " + std::to_string(inAnchor);
		}
		const std::string rule = "in a JSON argument a quote alone is \\\" and each backslash of the text is \\\\";
		if(anchorHasMore) return "; the anchor has a backslash there that the file has not: " + rule;
		return "; the file has a backslash there that the anchor has not: " + rule;
	}
}

std::string lineParting::words(std::string_view anchorLine, std::string_view wholeFileLine) {
	const std::string_view fileLine = fromAnchorStart(anchorLine, wholeFileLine);
	const std::size_t differing = alikeLength(anchorLine, fileLine);
	const std::size_t at = std::min(utf8Text::charStart(anchorLine, differing), utf8Text::charStart(fileLine, differing));
	const std::size_t character = encoding::length(anchorLine.substr(0, at)) + 1;
	const std::string shown = "first difference at character " + std::to_string(character) + ": "
		+ shownFrom(anchorLine, at) + " in the anchor, " + shownFrom(fileLine, at) + " in the file";
	const std::string lookAlike = lookAlikes::words(anchorLine, fileLine, at);
	if(!lookAlike.empty()) return shown + lookAlike;
	return shown + escapingWords(anchorLine, fileLine, differing) + spacingWords(anchorLine, fileLine, differing);
}

std::string lineParting::quotable(std::string_view line) {
	return utf8Text::clipped(line, LONGEST_QUOTED);
}

std::string lineParting::blankWords(std::string_view run) {
	const long long tabs = text::countOf(run, "\t");
	const long long returns = text::countOf(run, "\r");
	const long long spaces = static_cast<long long>(run.size()) - tabs - returns;
	Strings words;
	if(tabs > 0) words.push_back(quantity::of(tabs, "tab", "tabs"));
	if(spaces > 0) words.push_back(quantity::of(spaces, "space", "spaces"));
	if(returns > 0) words.push_back(quantity::of(returns, "carriage return", "carriage returns"));
	return text::join(" + ", words);
}
