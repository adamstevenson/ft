#include "lineHistory.h"

#include "fail.h"
#include "ftReport.h"
#include "wording.h"

#include <algorithm>

namespace {
	std::size_t newlinesIn(std::string_view text) {
		return static_cast<std::size_t>(textLines::breaksIn(text));
	}

	bool startsLine(std::string_view text, std::size_t offset) {
		return offset == 0 || text[offset - 1] == '\n';
	}

	// Whether the line an edit ends in keeps its place behind the edit, rather than being joined to its last line.
	bool leavesNextLine(std::string_view text, const textEdit& edit) {
		if(!startsLine(text, edit.end())) return false;
		if(edit.replacement.empty()) return startsLine(text, edit.offset);
		return edit.replacement.ends_with('\n');
	}

	// Takes the first line, with its line break, off the text.
	std::string_view nextLine(std::string_view& text) {
		const std::string_view line = text.substr(0, std::min(text.find('\n'), text.size() - 1) + 1);
		text.remove_prefix(line.size());
		return line;
	}
}

std::size_t lineHistory::offsetOf(const std::string& text, long long line) {
	std::size_t offset = 0;
	for(long long passed = 1; passed < line && offset < text.size(); passed++) {
		offset = std::min(text.find('\n', offset), text.size() - 1) + 1;
	}
	return offset;
}

lineHistory::lineHistory(std::string_view bytes) {
	lines.reserve(newlinesIn(bytes) + 1);
	std::size_t start = 0;
	while(start < bytes.size()) {
		const std::size_t newline = bytes.find('\n', start);
		total++;
		if(newline == text::npos) {
			lines.push_back({total, false, !lines.empty() && lines.back().isCrlf});
			return;
		}
		lines.push_back({total, false, newline > start && bytes[newline - 1] == '\r'});
		start = newline + 1;
	}
}

bool lineHistory::hasCrlf() const {
	return std::any_of(lines.begin(), lines.end(), [](const line& listed) { return listed.isCrlf; });
}

void lineHistory::change(const std::string& text, const std::vector<textEdit>& edits, bool isByAddress) {
	const std::string_view whole = text;
	std::size_t counted = edits.front().offset;
	std::size_t first = newlinesIn(whole.substr(0, counted));
	const std::size_t touched = std::min(first, lines.size());
	// What comes in the place of the lines from the first edit's to the last one's.
	std::vector<line> kept;
	std::size_t copied = touched;
	for(const textEdit& edit : edits) {
		first += newlinesIn(whole.substr(counted, edit.offset - counted));
		counted = edit.offset;
		std::size_t end = first + newlinesIn(whole.substr(edit.offset, edit.length));
		std::size_t count = newlinesIn(edit.replacement);
		if(!leavesNextLine(whole, edit)) {
			end++;
			count++;
		}
		const std::size_t from = std::clamp(first, copied, lines.size());
		end = std::clamp(end, from, lines.size());
		std::vector<line> taken;
		if(first < copied && !kept.empty()) {
			// The edit before this one ended in the line where this one starts, and has put it in kept.
			taken.push_back(kept.back());
			kept.pop_back();
		}
		const auto listed = lines.begin();
		kept.insert(kept.end(), listed + static_cast<std::ptrdiff_t>(copied), listed + static_cast<std::ptrdiff_t>(from));
		taken.insert(taken.end(), listed + static_cast<std::ptrdiff_t>(from), listed + static_cast<std::ptrdiff_t>(end));
		if(!isByAddress && taken.size() == count) {
			taken = changedWhereOther(std::move(taken), whole.substr(edit.offset, edit.length), edit.replacement);
		} else {
			taken = replacing(taken, count);
		}
		kept.insert(kept.end(), taken.begin(), taken.end());
		copied = end;
	}
	const auto behind = lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(touched),
		lines.begin() + static_cast<std::ptrdiff_t>(copied));
	lines.insert(behind, kept.begin(), kept.end());
}

std::vector<lineHistory::line> lineHistory::replacing(const std::vector<line>& taken, std::size_t count) {
	if(taken.empty()) return {};
	const std::size_t last = taken.size() - 1;
	std::vector<line> put;
	for(std::size_t index = 0; index < count; index++) {
		put.push_back({taken[0].number, true, taken[std::min(index, last)].isCrlf});
	}
	return put;
}

std::vector<lineHistory::line> lineHistory::changedWhereOther(std::vector<line> taken, std::string_view removed,
	std::string_view replacement) {
	for(line& listed : taken) {
		if(nextLine(removed) != nextLine(replacement)) listed.isChanged = true;
	}
	return taken;
}

std::vector<lineHistory::line>::const_iterator lineHistory::firstFrom(long long number) const {
	return std::lower_bound(lines.begin(), lines.end(), number,
		[](const line& listed, long long sought) { return listed.number < sought; });
}

lineAddress lineHistory::placeOf(const lineAddress& address) const {
	if(address.start < 1 || address.start > total) {
		fail("line " + std::to_string(address.start) + " is outside 1.." + std::to_string(total), FT_NO_MATCH);
	}
	if(address.end < address.start) {
		fail("end line " + std::to_string(address.end) + " is before start line " + std::to_string(address.start),
			FT_NO_MATCH);
	}
	const long long last = std::min(address.end, total);
	const auto first = firstFrom(address.start);
	auto found = first;
	for(long long number = address.start; number <= last; number++) {
		if(found == lines.end() || found->number != number || found->isChanged) {
			fail("line " + std::to_string(number) + " is changed by an earlier edit of this batch, so it cannot be addressed "
				"again — make the two one edit", FT_NO_MATCH);
		}
		found++;
	}
	return {first - lines.begin() + 1, found - lines.begin()};
}

long long lineHistory::placeOf(long long line) const {
	if(line > total) return std::ssize(lines) + line - total;
	return firstFrom(line) - lines.begin() + 1;
}

std::string lineHistory::bytesOf(std::string text) const {
	if(!hasCrlf()) return text;
	std::string bytes;
	bytes.reserve(text.size() + lines.size());
	std::size_t copied = 0;
	for(const line& listed : lines) {
		const std::size_t newline = text.find('\n', copied);
		if(newline == text::npos) break;
		bytes.append(text, copied, newline - copied);
		if(listed.isCrlf) bytes += '\r';
		bytes += '\n';
		copied = newline + 1;
	}
	return bytes.append(text, copied);
}
