#pragma once
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

// How often each value occurs, in the order the values were first met. A value met before costs no copy.
class valueCounts {
public:
	struct entry {
		std::string value;
		long long count;
		// Of the value, kept so that a table grows and counts are joined without hashing it again.
		std::size_t hash;
	};

	valueCounts() = default;
	valueCounts(valueCounts&&) = default;
	valueCounts& operator=(valueCounts&&) = default;

	void add(std::string_view value) { add(value, std::hash<std::string_view>()(value), 1); }
	// Takes in the counts of the values met after these.
	void join(const valueCounts& later);
	bool has(std::string_view value) const { return countOf(value) > 0; }
	long long countOf(std::string_view value) const;
	// How many values are distinct.
	std::size_t size() const { return entries.size(); }
	// The same when letter case is ignored; size() when there are too many to fold.
	std::size_t sizeInAnyCase() const;
	// How many were counted.
	long long total() const { return counted; }
	// Empty when nothing was counted.
	std::string_view firstValue() const;
	// Those counted at least this often, in the order first met. They point into these counts.
	std::vector<const entry*> frequent(long long least = 1) const;
	// The most frequent first, ties in the order first met.
	std::vector<const entry*> commonest(std::size_t most) const;

private:
	// A deque does not move them as it grows.
	std::deque<entry> entries;
	// A hash table whose size is a power of two: the number of an entry counted from 1, 0 for a free place. A value
	// stands at the first place free when it came, from the one its hash gives on. A map of the standard library, which
	// allocates for every value, takes several times as long over a log with a value of its own on most lines.
	std::vector<std::uint32_t> places;
	long long counted = 0;

	void add(std::string_view value, std::size_t hash, long long times);
	// Where the value stands or would be put.
	std::size_t placeOf(std::string_view value, std::size_t hash) const;
	void grow();
};
