#include "valueCounts.h"

#include "text.h"

#include <algorithm>
#include <unordered_set>

namespace {
	constexpr std::size_t FEWEST_PLACES = 64;
	constexpr std::size_t MOST_FOLDED = 100000;
}

void valueCounts::join(const valueCounts& later) {
	for(const entry& entry : later.entries) add(entry.value, entry.hash, entry.count);
}

void valueCounts::add(std::string_view value, std::size_t hash, long long times) {
	if(entries.size() * 2 >= places.size()) grow();
	counted += times;
	std::uint32_t& place = places[placeOf(value, hash)];
	if(place != 0) {
		entries[place - 1].count += times;
		return;
	}
	entries.push_back({std::string(value), times, hash});
	place = static_cast<std::uint32_t>(entries.size());
}

long long valueCounts::countOf(std::string_view value) const {
	if(places.empty()) return 0;
	const std::uint32_t place = places[placeOf(value, std::hash<std::string_view>()(value))];
	if(place == 0) return 0;
	return entries[place - 1].count;
}

std::size_t valueCounts::placeOf(std::string_view value, std::size_t hash) const {
	const std::size_t mask = places.size() - 1;
	std::size_t at = hash & mask;
	while(places[at] != 0) {
		const entry& known = entries[places[at] - 1];
		if(known.hash == hash && known.value == value) return at;
		at = (at + 1) & mask;
	}
	return at;
}

void valueCounts::grow() {
	places.assign(std::max(FEWEST_PLACES, places.size() * 2), 0);
	const std::size_t mask = places.size() - 1;
	std::uint32_t number = 0;
	for(const entry& entry : entries) {
		number++;
		std::size_t at = entry.hash & mask;
		while(places[at] != 0) at = (at + 1) & mask;
		places[at] = number;
	}
}

std::size_t valueCounts::sizeInAnyCase() const {
	if(entries.size() > MOST_FOLDED) return entries.size();
	std::unordered_set<std::string> folded;
	for(const entry& entry : entries) folded.insert(text::lower(entry.value));
	return folded.size();
}

std::string_view valueCounts::firstValue() const {
	if(entries.empty()) return {};
	return entries.front().value;
}

std::vector<const valueCounts::entry*> valueCounts::frequent(long long least) const {
	std::vector<const entry*> chosen;
	for(const entry& entry : entries) {
		if(entry.count >= least) chosen.push_back(&entry);
	}
	return chosen;
}

std::vector<const valueCounts::entry*> valueCounts::commonest(std::size_t most) const {
	std::vector<const entry*> ordered = frequent();
	std::stable_sort(ordered.begin(), ordered.end(),
		[](const entry* left, const entry* right) { return left->count > right->count; });
	if(ordered.size() > most) ordered.resize(most);
	return ordered;
}
