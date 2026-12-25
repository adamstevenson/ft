#include "landedEdits.h"

#include "text.h"
#include "wording.h"

#include <algorithm>

namespace {
	// Each is moved along by every edit after it.
	constexpr std::size_t MOST_FOLLOWED = 1000;
	constexpr std::size_t MOST_SHOWN = 40;

	struct lineRun {
		long long first;
		long long last;
	};

	std::string wordsOf(const lineRun& run) {
		const std::string shown = "L" + std::to_string(run.first);
		if(run.last == run.first) return shown;
		return shown + "-" + std::to_string(run.last);
	}

	// In the order of the lines, those that touch as one.
	std::string listed(std::vector<lineRun> runs) {
		std::ranges::stable_sort(runs, {}, &lineRun::first);
		std::vector<lineRun> joined;
		for(const lineRun& run : runs) {
			if(!joined.empty() && run.first <= joined.back().last + 1) {
				joined.back().last = std::max(joined.back().last, run.last);
			} else {
				joined.push_back(run);
			}
		}
		Strings shown;
		for(const lineRun& run : joined) {
			if(shown.size() < MOST_SHOWN) shown.push_back(wordsOf(run));
		}
		if(joined.size() > shown.size()) shown.push_back(std::to_string(joined.size() - shown.size()) + " more");
		return text::join(", ", shown);
	}

	// Tells the line of an offset without counting from the start for each.
	class lineIndex {
	public:
		explicit lineIndex(const std::string& text) {
			std::size_t offset = text.find('\n');
			while(offset != text::npos) {
				newlines.push_back(offset);
				offset = text.find('\n', offset + 1);
			}
		}

		long long lineOf(std::size_t offset) const {
			return 1 + (std::ranges::lower_bound(newlines, offset) - newlines.begin());
		}

	private:
		std::vector<std::size_t> newlines;
	};
}

void landedEdits::add(const batchSegment& segment, const std::vector<textEdit>& edits) {
	for(landing& earlier : landings) earlier.place.moveAlong(edits);
	if(!segment.hint && !segment.takesEveryMatch) return;
	const std::vector<editPlace> places = editPlace::of(edits);
	const std::size_t count = places.size();
	for(std::size_t index = 0; index < count; index++) {
		if(landings.size() < MOST_FOLLOWED) {
			landings.push_back({places[index], edits[index].replacement.empty()});
		} else {
			unlisted++;
		}
	}
}

std::string landedEdits::words(const std::string& updated) const {
	if(landings.empty()) return "";
	const lineIndex lines(updated);
	std::vector<lineRun> written;
	std::vector<lineRun> cuts;
	for(const auto& [place, isCut] : landings) {
		const std::size_t start = std::min(updated.find_first_not_of('\n', place.start), place.end);
		const std::string_view landed = text::trimmed(std::string_view(updated).substr(start, place.end - start), "\n");
		const lineRun run{lines.lineOf(start), lines.lineOf(start + landed.size())};
		if(isCut) {
			cuts.push_back(run);
		} else {
			written.push_back(run);
		}
	}
	Strings shown;
	if(!written.empty()) shown.push_back(listed(written));
	if(!cuts.empty()) shown.push_back("cut above " + listed(cuts));
	if(unlisted > 0) shown.push_back(quantity::of(unlisted, "more place", "more places"));
	return text::join("; ", shown);
}
