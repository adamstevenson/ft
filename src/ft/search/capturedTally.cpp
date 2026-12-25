#include "capturedTally.h"

#include "accessLogLine.h"
#include "toolMentions.h"
#include "wording.h"

namespace {
	constexpr std::size_t SHOWN_VALUES = 15;

	template<typename Entry>
	bool isCommoner(const Entry& left, const Entry& right) {
		return left.second > right.second;
	}

	// The number a match is, less the spaces and quotes around it; no text at all for any other match.
	std::string_view numberIn(std::string_view match) {
		const std::string_view inner = text::trimmed(match, " \t\"");
		if(text::isDigits(inner)) return inner;
		return {};
	}
}

void capturedFields::add(std::string_view line, const std::vector<std::string_view>& groups) {
	const std::vector<accessLogLine::span> spans = accessLogLine::fieldSpans(line);
	if(spans.empty()) return;
	const auto land = [&](std::size_t group, std::string_view taken) {
		if(taken.data() == nullptr) return;
		const std::string field = accessLogLine::fieldAt(spans, static_cast<std::size_t>(taken.data() - line.data()));
		if(!field.empty()) landed[group][field]++;
	};
	const std::size_t groupCount = groups.size();
	if(groupCount == 1) land(0, numberIn(groups[0]));
	for(std::size_t group = 1; group < groupCount; group++) land(group, groups[group]);
}

std::string capturedFields::words() const {
	for(const auto& [group, found] : landed) {
		if(found.size() < 2) continue;
		orderedMap<std::string, long long> fields = found;
		fields.sort(isCommoner<std::pair<std::string, long long>>);
		Strings parts;
		for(const auto& [field, lines] : fields) parts.push_back(field + " on " + quantity::of(lines, "line", "lines"));
		std::string subject = "the match";
		if(group > 0) subject = "group " + std::to_string(group);
		return subject + " landed in " + text::join(" and ", parts)
			+ " of these access-log lines, so it mixes"
			" fields: where=<field>>=N with one of " + text::join(", ", fields.keys()) + " reads that one field by name";
	}
	return "";
}

void capturedTally::add(std::string_view line, const std::vector<std::string_view>& groups) {
	lineCount++;
	fields.add(line, groups);
	counts[std::string(groups[1])]++;
}

bool capturedTally::isTelling() const {
	if(lineCount <= LEAST_MATCHES) return false;
	return counts.size() > 1 || !counts.front().first.empty() || !fields.words().empty();
}

std::string capturedTally::text() const {
	orderedMap<std::string, long long> commonest = counts;
	commonest.sort(isCommoner<std::pair<std::string, long long>>);
	Strings parts;
	for(const auto& [value, count] : commonest) {
		if(parts.size() == SHOWN_VALUES) break;
		std::string named = value;
		if(named.empty()) named = "(empty)";
		parts.push_back(named + " ×" + std::to_string(count));
	}
	if(counts.size() > SHOWN_VALUES) {
		parts.push_back(quantity::of(counts.size() - SHOWN_VALUES, "more value", "more values"));
	}
	std::string mixed = fields.words();
	if(!mixed.empty()) mixed = "; " + mixed;
	return "group 1 over " + std::to_string(lineCount) + " matching lines: " + text::join(", ", parts)
		+ allDistinctWords() + mixed;
}

// Every value once is a group that counts nothing (a whole timestamp where the minute was meant); measured: a
// run read "×1, ×1, ..." and went on to sample hours by hand.
std::string capturedTally::allDistinctWords() const {
	if(static_cast<long long>(counts.size()) < lineCount || lineCount < 2) return "";
	return "; all " + std::to_string(lineCount) + " values are distinct, so nothing is counted: "
		"capture a shorter part (the minute of a"
		" timestamp, a prefix) to group them" + toolMentions::advice(", or ft_tally to count");
}
