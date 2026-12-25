#pragma once
#include "byteStream.h"
#include "lineScan.h"
#include "nearMisses.h"
#include "text.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Tells which patterns of a search a file may hold a line for, so that the ordered search opens only those files.
// It keeps no state while it reads, so many threads ask one sieve about many files at once.
class fileSieve {
public:
	// The patterns that may find something in one file; one that is not in it finds nothing for certain.
	class possiblePatterns {
	public:
		static possiblePatterns all() { return possiblePatterns(~std::uint64_t{0}); }
		static possiblePatterns none() { return possiblePatterns(0); }
		void add(std::size_t pattern) { bits |= bitOf(pattern); }
		// A pattern past the ones there is room for always may.
		bool has(std::size_t pattern) const { return pattern >= ROOM || (bits & bitOf(pattern)) != 0; }

	private:
		static constexpr std::size_t ROOM = 64;
		std::uint64_t bits;

		explicit possiblePatterns(std::uint64_t bits) : bits(bits) {}
		static std::uint64_t bitOf(std::size_t pattern) {
			if(pattern >= ROOM) return 0;
			return std::uint64_t{1} << pattern;
		}
	};

	// Adds the next pattern of the search, delimited, with the needle every line it matches holds and the literals whose
	// near misses are looked for too.
	void add(const std::string& pattern, const std::string& needle, const nearMisses& misses) {
		patterns.push_back({lineMatcher({pattern}), needle, misses});
	}

	possiblePatterns possibleIn(std::string_view text) const;
	// The same for a file too large to hold, known only for a single pattern with a text that all it finds holds.
	possiblePatterns possibleIn(byteStream& stream) const;
	bool readsStreams() const;

private:
	struct sought {
		lineMatcher matcher;
		std::string needle;
		nearMisses misses;

		bool isPossibleIn(std::string_view text) const;
	};

	std::vector<sought> patterns;
};
