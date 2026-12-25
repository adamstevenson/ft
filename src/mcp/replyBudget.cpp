#include "replyBudget.h"

#include "regex.h"
#include "text.h"
#include "wording.h"

#include <algorithm>
#include <numeric>

namespace {
	// The room kept for the note on what was left out.
	constexpr std::size_t NOTE_BYTES = 200;
	const std::string CUT_NOTE = "~^(?:only|line \\d+) .*\\bfit in (?:one|this) answer\\b~";

	std::size_t lineCount(const std::string& text) {
		return static_cast<std::size_t>(text::countOf(text, "\n")) + 1;
	}
}

ftResult replyBudget::fitted(const ftResult& result, std::size_t bytes) {
	if(result.text().size() <= bytes) return result;
	if(result.within) return result.within(bytes);
	return firstLines(result, bytes);
}

std::vector<ftResult> replyBudget::fittedTogether(std::vector<ftResult> results, std::size_t bytes) {
	std::vector<std::size_t> sizes;
	for(const ftResult& result : results) sizes.push_back(result.text().size());
	const std::vector<std::size_t> granted = shares(sizes, bytes);
	const std::size_t count = results.size();
	for(std::size_t index = 0; index < count; index++) results[index] = fitted(results[index], granted[index]);
	return results;
}

std::size_t replyBudget::countFitting(const std::vector<ftResult>& results, std::size_t bytes, std::size_t joining) {
	std::size_t used = 0;
	std::size_t count = 0;
	for(const ftResult& result : results) {
		used += std::min(result.text().size(), LEAST_PART) + joining;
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
	if(body.size() <= room) return result;
	ftResult shorter = result;
	const std::size_t newline = body.rfind('\n', room);
	if(newline == text::npos) {
		shorter.body = body.substr(0, utf8Text::charStart(body, room));
		shorter.notes.push_back(cutNote(shorter.body.size(), body.size(), "bytes"));
	} else {
		shorter.body = body.substr(0, newline);
		shorter.notes.push_back(cutNote(lineCount(shorter.body), lineCount(body), "lines"));
	}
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
