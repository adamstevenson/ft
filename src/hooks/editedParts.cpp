#include "editedParts.h"

#include "codeReview.h"
#include "text.h"

#include <algorithm>
#include <set>
#include <vector>

namespace {
	constexpr std::size_t CONTEXT_LINES = 15;
	// A text that more lines hold, such as "}" or "return;", does not tell where it was written.
	constexpr std::size_t MOST_PLACES = 3;
	constexpr std::size_t MOST_BYTES = 48000;
	// Of a line, as one of a minified file may be megabytes long.
	constexpr std::size_t LINE_CLIP = 1000;
	const std::string GAP = "...\n";

	// The indexes of the lines that hold the text, none when that does not tell its place.
	std::vector<std::size_t> placesOf(const std::string& text, const Strings& lines) {
		std::vector<std::size_t> places;
		const std::size_t count = lines.size();
		for(std::size_t index = 0; index < count; index++) {
			if(!text::contains(lines[index], text)) continue;
			if(places.size() == MOST_PLACES) return {};
			places.push_back(index);
		}
		return places;
	}

	std::set<std::size_t> writtenLines(const std::string& written, const Strings& lines) {
		std::set<std::string> texts;
		for(const std::string& line : text::split("\n", written)) texts.insert(text::trim(line));
		texts.erase("");
		std::set<std::size_t> found;
		for(const std::string& text : texts) {
			for(const std::size_t place : placesOf(text, lines)) found.insert(place);
		}
		return found;
	}
}

std::string editedParts::of(const std::string& content, const std::string& written) {
	const Strings lines = text::split("\n", text::trimRight(content, "\n"));
	std::string parts;
	std::size_t next = 0;
	for(const std::size_t place : writtenLines(written, lines)) {
		if(parts.size() > MOST_BYTES) {
			return parts + "... and more was written from line " + std::to_string(place + 1) + " on; read it in the file\n";
		}
		const std::size_t first = std::max(next, place - std::min(place, CONTEXT_LINES));
		const std::size_t end = std::min(place + CONTEXT_LINES + 1, lines.size());
		if(first > next) parts += GAP;
		for(std::size_t index = first; index < end; index++) {
			parts += std::to_string(index + 1) + ":" + codeReview::clippedLine(lines[index], LINE_CLIP) + "\n";
		}
		next = end;
	}
	if(!parts.empty() && next < lines.size()) parts += GAP;
	return parts;
}
