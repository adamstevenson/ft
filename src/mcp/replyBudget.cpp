#include "replyBudget.h"

#include "regex.h"
#include "text.h"
#include "wording.h"

#include <algorithm>
#include <numeric>
#include <tuple>
#include <unordered_set>
#include <utility>

namespace {
	// The room kept for the note on what was left out.
	constexpr std::size_t NOTE_BYTES = 200;
	// The least shown of a body, or of a verdict that is cut.
	constexpr std::size_t LEAST_LINES = 200;
	const std::string CUT_NOTE = "~^(?:only|line \\d+) .*\\bfit in (?:one|this) answer\\b~";

	std::size_t lineCount(const std::string& text) {
		return static_cast<std::size_t>(text::countOf(text, "\n")) + 1;
	}

	// The least a result can be cut to beside others: its notes, which are never cut, but for those already said, and
	// what is kept of its verdict and its lines.
	std::size_t leastOf(const ftResult& result, std::unordered_set<std::string>& said) {
		std::size_t notes = 0;
		for(const std::string& note : result.notes) {
			if(said.insert(note).second) notes += std::string_view(ftResult::NOTE_PREFIX).size() + note.size() + 1;
		}
		const std::size_t verdict = std::min(result.verdict.size(), replyBudget::LEAST_PART);
		const std::size_t cut = std::max(replyBudget::LEAST_PART, verdict + notes + LEAST_LINES + NOTE_BYTES);
		return std::min(result.withoutNotes().size() + notes, cut);
	}

	// The first of a text's lines that fit in the room, or the start of a first line longer than that, and the note on
	// how much is left out.
	std::pair<std::string, std::string> cutText(const std::string& text, std::size_t room) {
		const std::size_t newline = text.rfind('\n', room);
		if(newline == text::npos) {
			const std::string start = text.substr(0, utf8Text::charStart(text, room));
			return {start, replyBudget::cutNote(start.size(), text.size(), "bytes")};
		}
		const std::string lines = text.substr(0, newline);
		return {lines, replyBudget::cutNote(lineCount(lines), lineCount(text), "lines")};
	}
}

ftResult replyBudget::fitted(const ftResult& result, std::size_t bytes) {
	if(result.text().size() <= bytes) return result;
	if(result.within) return result.within(bytes);
	return firstLines(result, bytes);
}

std::vector<ftResult> replyBudget::fittedTogether(std::vector<ftResult> results, std::size_t bytes) {
	std::vector<std::size_t> sizes;
	std::vector<std::size_t> least;
	for(const ftResult& result : results) {
		std::unordered_set<std::string> said;
		sizes.push_back(result.text().size());
		least.push_back(std::min(sizes.back(), leastOf(result, said)));
	}
	const std::size_t count = results.size();
	const std::size_t needed = std::accumulate(least.begin(), least.end(), std::size_t{0});
	std::vector<std::size_t> granted;
	if(needed > bytes) {
		granted = shares(sizes, bytes);
	} else {
		// One with long notes would go over an equal share, so each has its least before the rest is shared.
		for(std::size_t index = 0; index < count; index++) sizes[index] -= least[index];
		granted = shares(sizes, bytes - needed);
		for(std::size_t index = 0; index < count; index++) granted[index] += least[index];
	}
	for(std::size_t index = 0; index < count; index++) results[index] = fitted(results[index], granted[index]);
	return results;
}

std::size_t replyBudget::countFitting(const std::vector<ftResult>& results, std::size_t bytes, std::size_t joining) {
	std::size_t used = 0;
	std::size_t count = 0;
	std::unordered_set<std::string> said;
	for(const ftResult& result : results) {
		used += leastOf(result, said) + joining;
		if(used > bytes && count > 0) break;
		count++;
	}
	return count;
}

std::string replyBudget::cutNote(std::size_t shown, std::size_t total, const std::string& unit) {
	return "only the first " + std::to_string(shown) + " of " + std::to_string(total) + " " + unit
		+ " fit in one answer; ask for less at a time to see the rest";
}

bool replyBudget::isCutNote(const std::string& note) {
	return regex::matches(CUT_NOTE, note);
}

ftResult replyBudget::firstLines(const ftResult& result, std::size_t bytes) {
	const std::string body = text::trimRight(result.body, "\n");
	const std::size_t besides = result.text().size() - std::min(result.text().size(), body.size()) + NOTE_BYTES;
	const std::size_t room = bytes - std::min(bytes, besides);
	ftResult shorter = result;
	std::string note;
	if(result.verdict.size() > bytes) {
		const std::string shown = result.withoutNotes();
		const std::size_t notes = result.text().size() - shown.size() + NOTE_BYTES;
		std::tie(shorter.verdict, note) = cutText(shown, std::max(LEAST_LINES, bytes - std::min(bytes, notes)));
		shorter.body = "";
	} else if(body.size() <= room) {
		return result;
	} else {
		std::tie(shorter.body, note) = cutText(body, room);
	}
	shorter.notes.push_back(note);
	return shorter;
}

std::vector<std::size_t> replyBudget::shares(const std::vector<std::size_t>& sizes, std::size_t bytes) {
	std::vector<std::size_t> bySize(sizes.size());
	std::iota(bySize.begin(), bySize.end(), std::size_t{0});
	std::ranges::stable_sort(bySize, {}, [&](std::size_t index) { return sizes[index]; });
	std::vector<std::size_t> granted(sizes.size());
	std::size_t left = bytes;
	std::size_t waiting = sizes.size();
	for(const std::size_t index : bySize) {
		granted[index] = std::min(sizes[index], left / waiting);
		left -= granted[index];
		waiting--;
	}
	return granted;
}
