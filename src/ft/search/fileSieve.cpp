#include "fileSieve.h"

bool fileSieve::sought::isPossibleIn(std::string_view text) const {
	if(misses.holdsLiteral(text)) return true;
	return text::contains(text, needle) && matcher.matchesIn(text);
}

fileSieve::possiblePatterns fileSieve::possibleIn(std::string_view text) const {
	if(patterns.empty()) return possiblePatterns::all();
	possiblePatterns possible = possiblePatterns::none();
	const std::size_t count = patterns.size();
	for(std::size_t index = 0; index < count; index++) {
		if(patterns[index].isPossibleIn(text)) possible.add(index);
	}
	return possible;
}

fileSieve::possiblePatterns fileSieve::possibleIn(byteStream& stream) const {
	if(!readsStreams()) return possiblePatterns::all();
	std::string_view line;
	if(lineScan(stream, patterns[0].needle).next(line) || !stream.isSound()) return possiblePatterns::all();
	return possiblePatterns::none();
}

bool fileSieve::readsStreams() const {
	return patterns.size() == 1 && !patterns[0].needle.empty() && patterns[0].misses.isOnLinesWith(patterns[0].needle);
}
