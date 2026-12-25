#pragma once
#include <algorithm>
#include <cstddef>
#include <unordered_map>
#include <utility>
#include <vector>

// A map that keeps the order its keys were first added in. Assigning to a key it has keeps its place.
// Few keys are looked through one by one; the index that finds one among many is made only then.
template<typename Key, typename Value>
class orderedMap {
public:
	using Entry = std::pair<Key, Value>;

	orderedMap() = default;

	orderedMap(std::initializer_list<Entry> given) {
		entries.reserve(given.size());
		for(const Entry& entry : given) (*this)[entry.first] = entry.second;
	}

	Value& operator[](const Key& key) {
		const std::size_t place = placeOf(key);
		if(place < entries.size()) return entries[place].second;
		entries.emplace_back(key, Value());
		if(entries.size() == INDEXED_FROM) indexAgain();
		if(entries.size() > INDEXED_FROM) places.emplace(key, entries.size() - 1);
		return entries.back().second;
	}

	// The value at key, or nullptr.
	Value* find(const Key& key) {
		const std::size_t place = placeOf(key);
		if(place == entries.size()) return nullptr;
		return &entries[place].second;
	}

	const Value* find(const Key& key) const {
		const std::size_t place = placeOf(key);
		if(place == entries.size()) return nullptr;
		return &entries[place].second;
	}

	Value get(const Key& key, const Value& fallback = Value()) const {
		const Value* found = find(key);
		if(found == nullptr) return fallback;
		return *found;
	}

	bool has(const Key& key) const {
		return placeOf(key) < entries.size();
	}

	void erase(const Key& key) {
		const std::size_t place = placeOf(key);
		if(place == entries.size()) return;
		entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(place));
		indexAgain();
	}

	void reserve(std::size_t size) {
		entries.reserve(size);
	}

	void clear() {
		entries.clear();
		places.clear();
	}

	std::vector<Key> keys() const {
		std::vector<Key> listed;
		listed.reserve(entries.size());
		for(const Entry& entry : entries) listed.push_back(entry.first);
		return listed;
	}

	std::vector<Value> values() const {
		std::vector<Value> listed;
		listed.reserve(entries.size());
		for(const Entry& entry : entries) listed.push_back(entry.second);
		return listed;
	}

	// isBefore takes two entries; entries it calls equal keep their order.
	template<typename Comparison>
	void sort(Comparison isBefore) {
		std::stable_sort(entries.begin(), entries.end(), isBefore);
		indexAgain();
	}

	void sortByKey() {
		sort([](const Entry& left, const Entry& right) { return left.first < right.first; });
	}

	std::size_t size() const { return entries.size(); }
	bool empty() const { return entries.empty(); }
	const Entry& front() const { return entries.front(); }
	const Entry& back() const { return entries.back(); }
	auto begin() { return entries.begin(); }
	auto end() { return entries.end(); }
	auto begin() const { return entries.begin(); }
	auto end() const { return entries.end(); }

	bool operator==(const orderedMap& other) const {
		return entries == other.entries;
	}

private:
	static constexpr std::size_t INDEXED_FROM = 16;
	std::vector<Entry> entries;
	std::unordered_map<Key, std::size_t> places;

	// Where the key is, or the number of entries when it is not here.
	std::size_t placeOf(const Key& key) const {
		if(entries.size() < INDEXED_FROM) {
			std::size_t place = 0;
			while(place < entries.size() && !(entries[place].first == key)) place++;
			return place;
		}
		const auto found = places.find(key);
		if(found == places.end()) return entries.size();
		return found->second;
	}

	void indexAgain() {
		places.clear();
		if(entries.size() < INDEXED_FROM) return;
		for(std::size_t place = 0; place < entries.size(); place++) places[entries[place].first] = place;
	}
};
