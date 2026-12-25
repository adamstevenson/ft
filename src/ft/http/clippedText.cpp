#include "clippedText.h"

#include "ftReport.h"
#include "wording.h"

#include <algorithm>

clippedText clippedText::of(const std::string& text, std::size_t limit) {
	std::size_t cut = text.size();
	if(cut > limit) cut = utf8Text::charStart(text, limit);
	return {text.substr(0, cut), text.size() - cut};
}

void clippedText::noteLeft(const std::string& words) const {
	if(left > 0) ftReport::note(std::to_string(left) + " more bytes" + words);
}

void clippedWriter::add(std::string_view text) {
	start += text.substr(0, room());
	size += text.size();
}

void clippedWriter::addSpaces(std::size_t count) {
	start.append(std::min(count, room()), ' ');
	size += count;
}

clippedText clippedWriter::finished() const {
	clippedText clipped = clippedText::of(start, limit);
	clipped.left = size - clipped.kept.size();
	return clipped;
}
