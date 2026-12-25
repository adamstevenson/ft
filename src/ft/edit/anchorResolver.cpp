#include "anchorResolver.h"

#include "anchorAlignment.h"
#include "editAdvice.h"
#include "fail.h"
#include "ftReport.h"
#include "lineHistory.h"
#include "nearMatch.h"
#include "wording.h"

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {
	constexpr std::size_t MOST_SITES = 1000;
	constexpr std::size_t SHOWN_SITES = 5;
	constexpr std::size_t PREVIEW_BYTES = 70;

	struct site {
		std::size_t offset;
		long long line;
	};

	long long newlinesBetween(const std::string& content, std::size_t from, std::size_t to) {
		return textLines::breaksIn(std::string_view(content).substr(from, to - from));
	}

	// memmem, as std::string::find is several times slower where the anchor's first letter is a common one.
	std::size_t offsetFrom(const std::string& content, const std::string& search, std::size_t from) {
		if(from > content.size()) return text::npos;
		const void* found = ::memmem(content.data() + from, content.size() - from, search.data(), search.size());
		if(found == nullptr) return text::npos;
		return static_cast<std::size_t>(static_cast<const char*>(found) - content.data());
	}

	// Those that start on the lines from first to before end, up to MOST_SITES. Overlapping sites count too: 'aa' is
	// twice in 'aaa'.
	std::vector<site> sitesOn(const std::string& content, const std::string& search, long long first,
		long long end) {
		std::vector<site> sites;
		long long line = first;
		std::size_t counted = lineHistory::offsetOf(content, first);
		std::size_t offset = offsetFrom(content, search, counted);
		while(offset != text::npos && sites.size() < MOST_SITES) {
			line += newlinesBetween(content, counted, offset);
			if(line >= end) break;
			counted = offset;
			sites.push_back({offset, line});
			offset = offsetFrom(content, search, offset + 1);
		}
		return sites;
	}

	std::vector<site> sitesOf(const std::string& content, const std::string& search) {
		return sitesOn(content, search, 1, LLONG_MAX);
	}

	std::string countOf(const std::vector<site>& sites) {
		const std::string count = std::to_string(sites.size());
		if(sites.size() == MOST_SITES) return count + " or more";
		return count;
	}

	// The line of the site nearest a line that has none; there is one before it or after it.
	long long nearestLine(const std::string& content, const std::string& search, long long line) {
		const std::size_t offset = lineHistory::offsetOf(content, line);
		const std::size_t before = content.rfind(search, offset);
		const std::size_t after = offsetFrom(content, search, offset);
		const long long firstAfter = 1 + newlinesBetween(content, 0, std::min(after, content.size()));
		if(before == text::npos) return firstAfter;
		const long long lastBefore = 1 + newlinesBetween(content, 0, before);
		if(after == text::npos || line - lastBefore <= firstAfter - line) return lastBefore;
		return firstAfter;
	}

	std::string preview(const std::string& search) {
		std::string firstLine = nearMatch::firstLine(search);
		if(firstLine.empty()) firstLine = search;
		if(firstLine.size() > PREVIEW_BYTES) {
			firstLine = firstLine.substr(0, utf8Text::charStart(firstLine, PREVIEW_BYTES - 3)) + "...";
		}
		firstLine = "'" + firstLine + "'";
		if(!text::contains(search, "\n")) return firstLine;
		return firstLine + " (+" + std::to_string(text::countOf(text::trimRight(search, "\n"), "\n")) + " more line(s))";
	}

	// The first lines the anchor is at, a row each, then the anchor.
	std::string shownSites(const std::vector<site>& sites, const std::string& search) {
		std::string shown;
		const std::size_t count = std::min(sites.size(), SHOWN_SITES);
		for(std::size_t index = 0; index < count; index++) shown += "\n    line " + std::to_string(sites[index].line);
		return shown + "\n  anchor: " + preview(search);
	}

	[[noreturn]] void failMissing(const std::string& content, const std::string& search,
		const std::optional<lineHint>& hint) {
		std::string message = "anchor not found: " + preview(search);
		std::string reason;
		if(hint) {
			reason = nearMatch::explainAt(content, search, *hint);
		} else {
			reason = nearMatch::explain(content, search);
		}
		if(!reason.empty()) message += "\n  " + reason;
		fail(message, FT_NO_MATCH);
	}

	// The site on the hinted line itself, nothing when there is none or several.
	std::optional<std::size_t> onlySiteOn(const std::vector<site>& sites, long long line) {
		std::optional<std::size_t> found;
		for(const site& each : sites) {
			if(each.line != line) continue;
			if(found) return std::nullopt;
			found = each.offset;
		}
		return found;
	}

	// The anchor stands in several places, all away from the hinted line. What parts it from the text at that line comes
	// first: the line is more often right than a copy of several lines is.
	[[noreturn]] void failElsewhere(const std::string& content, const std::string& search,
		const std::vector<site>& sites, const lineHint& hint) {
		const long long nearest = nearestLine(content, search, hint.line);
		const std::string nearestShown = std::to_string(nearest + hint.given - hint.line);
		const std::string message = "anchor matches " + countOf(sites) + " sites but none within @"
			+ std::to_string(hint.given);
		const std::string there = anchorAlignment::explainAt(content, search, hint);
		if(there.empty()) fail(message + " (nearest: line " + nearestShown + ") — re-read the file", FT_NO_MATCH);
		fail(message + ".\n  At the hint: " + there + ". If that is the place, put the anchor right there.\n  The nearest "
			"full match is another place, line " + nearestShown + ", " + std::to_string(std::abs(nearest - hint.line))
			+ " lines away", FT_NO_MATCH);
	}

	// A neighbour of the hinted line may hold the anchor only since an earlier edit of the batch wrote it there, as when
	// lines trade their values, so the hinted line comes before its neighbours.
	std::size_t siteNear(const std::string& content, const std::string& search, const lineHint& hint) {
		const std::string label = "@" + std::to_string(hint.given);
		const std::vector<site> near = sitesOn(content, search, std::max(1LL, hint.line - lineHint::SLOP),
			hint.line + lineHint::SLOP + 1);
		if(near.size() == 1) return near[0].offset;
		if(const std::optional<std::size_t> hinted = onlySiteOn(near, hint.line)) return *hinted;
		if(near.size() > 1) {
			fail("anchor matches " + countOf(near) + " sites within " + label
				+ ", so it is ambiguous — extend the anchor:"
				+ shownSites(near, search), FT_NO_MATCH);
		}
		const std::vector<site> sites = sitesOf(content, search);
		if(sites.empty()) failMissing(content, search, hint);
		if(sites.size() == 1) {
			ftReport::note("anchor found at line " + std::to_string(sites[0].line) + ", outside " + label
				+ " — applied (unique match)");
			return sites[0].offset;
		}
		failElsewhere(content, search, sites, hint);
	}
}

std::size_t anchorResolver::resolve(const std::string& content, const std::string& search,
	const std::optional<lineHint>& hint) {
	if(search.empty()) fail("an empty anchor cannot be resolved");
	if(hint) return siteNear(content, search, *hint);
	const std::vector<site> sites = sitesOf(content, search);
	if(sites.empty()) failMissing(content, search, hint);
	if(sites.size() == 1) return sites[0].offset;
	fail("anchor matches " + countOf(sites) + " sites, so it is ambiguous — extend it until it is unique, or "
		+ editAdvice::PIN_ONE_SITE.onCommandLine + ":" + shownSites(sites, search), FT_NO_MATCH);
}

std::size_t anchorResolver::pick(const std::vector<long long>& lines, const lineHint& hint, const std::string& what) {
	std::size_t nearest = 0;
	std::size_t nearCount = 0;
	const std::size_t count = lines.size();
	for(std::size_t index = 0; index < count; index++) {
		const long long away = std::abs(lines[index] - hint.line);
		if(away <= lineHint::SLOP) nearCount++;
		if(away < std::abs(lines[nearest] - hint.line)) nearest = index;
	}
	if(lines[nearest] == hint.line || nearCount == 1) return nearest;
	const std::string label = "@" + std::to_string(hint.given);
	const std::string line = std::to_string(lines[nearest] + hint.given - hint.line);
	if(count == 1) {
		ftReport::note(what + " line " + line + " alone, outside " + label + " — applied (unique match)");
		return nearest;
	}
	fail(what + " " + std::to_string(count) + " lines, but not line " + label + " itself; the nearest is line " + line,
		FT_NO_MATCH);
}
