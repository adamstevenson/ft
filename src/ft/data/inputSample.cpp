#include "inputSample.h"

#include "decodedStream.h"
#include "ftReport.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>

int inputSample::noResult(const std::string& sentence, const std::string& source, const Strings& sample) {
	if(sample.empty()) return ftReport::noResult(sentence);
	Strings shown = sample;
	shown.insert(shown.begin(), label(source));
	return ftReport::noResultShowing(sentence, shown);
}

int inputSample::noResultInFile(const std::string& sentence, const std::string& path) {
	return noResult(sentence, shownPath::of(path), ofFile(path));
}

std::string inputSample::label(const std::string& source) {
	return "first lines of " + source + ", to fit the pattern to:";
}

Strings inputSample::ofFile(const std::string& path) {
	return of(*decodedStream::open(path));
}

Strings inputSample::of(byteStream& stream) {
	// One clip more, so that a line the read ends in is long enough to be shown clipped.
	const std::string top = stream.read(BYTES_LOOKED_AT + CLIP + 1);
	const std::size_t end = std::min(top.size(), BYTES_LOOKED_AT);
	Strings sample;
	std::size_t at = 0;
	for(int looked = 0; looked < LINES_LOOKED_AT && sample.size() < LINES && at < end; looked++) {
		const std::size_t newline = std::min(top.find('\n', at), top.size());
		const std::string line = text::trimRight(std::string_view(top).substr(at, newline - at), "\r");
		if(!text::trimmed(line).empty()) sample.push_back(utf8Text::clipped(line, CLIP));
		at = newline + 1;
	}
	return sample;
}
