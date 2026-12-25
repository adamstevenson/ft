#include "editPlace.h"

#include "text.h"

#include <algorithm>

namespace {
	// Where a place in a text is once these edits of it are made; a place inside one stays as far from its start.
	std::size_t placeAfter(const std::vector<textEdit>& edits, std::size_t place) {
		std::size_t moved = place;
		for(const textEdit& edit : edits) {
			if(edit.offset >= place) break;
			if(place < edit.end()) {
				const std::size_t inside = place - edit.offset;
				return moved - inside + std::min(inside, edit.replacement.size());
			}
			moved = moved + edit.replacement.size() - edit.length;
		}
		return moved;
	}
}

std::vector<editPlace> editPlace::of(const std::vector<textEdit>& edits) {
	std::vector<editPlace> places;
	// What the edits before one have added to the text, less what they took.
	std::size_t written = 0;
	std::size_t removed = 0;
	for(const textEdit& edit : edits) {
		const std::size_t start = edit.offset + written - removed;
		places.push_back({start, start + edit.replacement.size()});
		written += edit.replacement.size();
		removed += edit.length;
	}
	return places;
}

void editPlace::moveAlong(const std::vector<textEdit>& edits) {
	start = placeAfter(edits, start);
	end = placeAfter(edits, end);
}

std::string editPlace::linesIn(std::string_view text) const {
	const std::size_t first = std::min(text.find_first_not_of('\n', start), end);
	const long long line = 1 + text::countOf(text.substr(0, first), "\n");
	const long long more = text::countOf(text::trimmed(text.substr(first, end - first), "\n"), "\n");
	const std::string words = "L" + std::to_string(line);
	if(more == 0) return words;
	return words + "-" + std::to_string(line + more);
}
