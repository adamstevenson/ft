#include "nearMatch.h"

#include "anchorAlignment.h"
#include "editAdvice.h"
#include "fittingPart.h"
#include "lineLikeness.h"
#include "lineParting.h"
#include "lookAlikes.h"
#include "regex.h"
#include "text.h"
#include "toolMentions.h"

#include <algorithm>

namespace {
	const std::string BLANK_RUNS = "~[ \\t]+~";
	const std::string LINE_NUMBERS = "~^\\d+[:\\t]~m";
	constexpr std::size_t SHORTEST_COMPARED = 4;
	constexpr double LEAST_SIMILAR_PERCENT = 60;

	std::string flattened(const std::string& text) {
		return regex::replace(BLANK_RUNS, " ", text::replace("\r\n", "\n", text));
	}

	// "\\\\d" for \d: one layer of escaping too many, in every backslash the anchor has.
	std::string halvedWords(const std::string& content, const std::string& search) {
		const long long given = text::countOf(search, "\\");
		if(given < 2) return "";
		const std::string halved = text::replace("\\\\", "\\", search);
		if(text::countOf(halved, "\\") * 2 != given) return "";
		const std::size_t place = content.find(halved);
		if(place == text::npos) return "";
		const long long line = 1 + text::countOf(std::string_view(content).substr(0, place), "\n");
		return "every backslash of the anchor is doubled: with half of them it is in the file, at L" + std::to_string(line)
			+ ". In the JSON a backslash of the file is \\\\, two signs; write 'with' the same way";
	}

	std::string besideAnchor(const std::string& anchorLine, long long number, const std::string& line) {
		return "closest line in the file, L" + std::to_string(number) + ":\n    yours: "
			+ lineParting::quotable(anchorLine) + "\n    file:  " + lineParting::quotable(line)
			+ "\n    " + lineParting::words(anchorLine, line);
	}

	std::string_view lineAt(std::string_view text, std::size_t place) {
		const std::size_t start = text.rfind('\n', place) + 1;
		return text.substr(start, text.find('\n', place) - start);
	}

	// "the text is present but the case differs: L1 has 'if (Foo)' where the anchor has 'if (foo)'.", '' when more
	// does.
	std::string caseWords(const std::string& content, const std::string& search) {
		const std::size_t place = text::lower(content).find(text::lower(search));
		if(place == text::npos) return "";
		const std::string_view there = std::string_view(content).substr(place, search.size());
		const auto parting = std::ranges::mismatch(there, search).in1;
		const std::size_t differing = static_cast<std::size_t>(parting - there.begin());
		const long long line = 1 + text::countOf(std::string_view(content).substr(0, place + differing), "\n");
		return "the text is present but the case differs: L" + std::to_string(line) + " has '"
			+ lineParting::quotable(lineAt(there, differing)) + "' where the anchor has '"
			+ lineParting::quotable(lineAt(search, differing)) + "'.";
	}

	// The most two texts of these lengths can be alike.
	double mostSimilarPercent(std::size_t one, std::size_t other) {
		return static_cast<double>(std::min(one, other)) * 200 / static_cast<double>(one + other);
	}

	// Finds the content's line most like the anchor's first one, or the part of a line that is, and shows the two
	// together, with the character where they part.
	std::string closestLine(const std::string& content, const std::string& search) {
		const std::string anchorLine = text::trim(nearMatch::firstLine(search));
		if(anchorLine.size() < SHORTEST_COMPARED) return "";
		if(const std::optional<fittingPart> same = fittingPart::sameButForSigns(content, anchorLine)) {
			if(same->text != anchorLine) return besideAnchor(anchorLine, same->line, same->text);
		}
		if(!lineLikeness::isWithinReach(anchorLine, content)) return "";
		std::string closest;
		double bestPercent = 0;
		long long number = 0;
		long long closestNumber = 0;
		std::size_t offset = 0;
		while(offset <= content.size()) {
			const std::size_t end = std::min(content.find('\n', offset), content.size());
			const std::string line = text::trim(std::string_view(content).substr(offset, end - offset));
			offset = end + 1;
			number++;
			if(mostSimilarPercent(anchorLine.size(), line.size()) < std::max(bestPercent, LEAST_SIMILAR_PERCENT)) continue;
			const double percent = text::similarPercent(anchorLine, line);
			if(percent <= bestPercent) continue;
			bestPercent = percent;
			closest = line;
			closestNumber = number;
		}
		if(bestPercent >= LEAST_SIMILAR_PERCENT) return besideAnchor(anchorLine, closestNumber, closest);
		const std::optional<fittingPart> part = fittingPart::closest(content, anchorLine);
		if(!part) return "";
		return besideAnchor(anchorLine, part->line, part->text);
	}
}

std::string nearMatch::explain(const std::string& content, const std::string& search) {
	const bool endingsDiffer = text::contains(content, "\r\n") && !text::contains(search, "\r");
	if(endingsDiffer && text::contains(text::replace("\r\n", "\n", content), search)) {
		return "the file uses CRLF line endings; the anchor uses LF. ft normally handles this — report it.";
	}
	const std::string halved = halvedWords(content, search);
	if(!halved.empty()) return halved;
	const std::string aligned = anchorAlignment::explain(content, search);
	if(!aligned.empty()) return aligned;
	const std::string flatContent = flattened(content);
	const std::string flatSearch = flattened(search);
	if(!flatSearch.empty() && text::contains(flatContent, flatSearch)) {
		return "the text IS present but whitespace differs (tabs vs spaces, or trailing space)."
			+ toolMentions::advice(" Copy the anchor verbatim from ft show output.");
	}
	if(!flatSearch.empty() && text::contains(text::lower(flatContent), text::lower(flatSearch))) {
		const std::string inOtherCase = caseWords(text::replace("\r\n", "\n", content),
			text::replace("\r\n", "\n", search));
		if(!inOtherCase.empty()) return inOtherCase;
		return text::trimRight("the text is present, but both its case and its whitespace differ; "
			+ closestLine(content, search), "; ");
	}
	// ft show prints "NN:content" (other readers "NN<tab>content"), and an anchor pasted with that prefix can never match.
	const std::string unnumbered = regex::replace(LINE_NUMBERS, "", search);
	if(unnumbered != search && text::contains(flatContent, flattened(unnumbered))) {
		return "the anchor starts with a line number" + toolMentions::advice(" copied from ft show output")
			+ "; that number is not file content."
			" Drop the \"NN:\" prefix from every anchor line, and " + editAdvice::PIN_THE_SITE.onCommandLine
			+ " if you need to.";
	}
	return closestLine(content, search);
}

std::string nearMatch::explainAt(const std::string& content, const std::string& search, const lineHint& hint) {
	const std::string there = anchorAlignment::explainAt(content, search, hint);
	if(!there.empty() && halvedWords(content, search).empty()) return there;
	return explain(content, search);
}

std::string nearMatch::firstLine(const std::string& text) {
	const std::size_t start = text.find_first_not_of('\n');
	if(start == text::npos) return "";
	return text.substr(start, text.find('\n', start) - start);
}
