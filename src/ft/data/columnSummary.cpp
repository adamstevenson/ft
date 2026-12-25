#include "columnSummary.h"

#include "tableRows.h"
#include "text.h"
#include "wording.h"

namespace {
	// Distinct values counted before the count stops growing, so a column of ids stays small.
	constexpr std::size_t DISTINCT_LIMIT = 100000;
	constexpr std::size_t TOP = 3;
	constexpr std::size_t VALUE_WIDTH = 24;

	std::string shown(std::string_view value) {
		return utf8Text::clipped(onOneLine(value), VALUE_WIDTH);
	}
}

void columnSummary::add(std::string_view cell) {
	const std::string_view value = text::trimmed(cell);
	if(value.empty()) {
		empty++;
		return;
	}
	countValue(value);
	totals.add(value);
}

void columnSummary::countValue(std::string_view value) {
	if(counts.size() >= DISTINCT_LIMIT && !counts.has(value)) {
		overflowed = true;
		return;
	}
	counts.add(value);
}

std::string columnSummary::distinctText() const {
	std::string distinct = std::to_string(counts.size());
	if(overflowed) distinct += "+";
	return distinct;
}

std::string columnSummary::valuesText() const {
	if(totals.filledCount() == 0) return "";
	if(totals.textCount() == 0) {
		return totals.rangeText() + ", mean " + totals.meanText() + ", sum " + totals.sumText();
	}
	const std::string first = shown(counts.firstValue());
	// The values met too late to be counted may be the commonest.
	if(overflowed) return "too many to rank, e.g. " + first;
	const bool areDistinct = static_cast<long long>(counts.size()) == totals.filledCount();
	if(areDistinct && counts.size() > TOP) return "all distinct, e.g. " + first;
	Strings top;
	for(const valueCounts::entry* entry : counts.commonest(TOP)) {
		top.push_back(shown(entry->value) + " " + std::to_string(entry->count));
	}
	return text::join(", ", top);
}
