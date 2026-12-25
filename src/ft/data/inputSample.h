#pragma once
#include "byteStream.h"
#include "text.h"

#include <string>
#include <string_view>

// The first lines of the input a search found nothing in, shown under its noResult sentence so the next call fits
// its pattern to them instead of guessing again: at most LINES non-blank lines, each clipped to CLIP bytes.
// Measured: a regex that wanted a space after a quote mark drew seven calls that each answered only "no values in
// 395 lines".
class inputSample {
public:
	static constexpr std::size_t LINES = 2;
	static constexpr std::size_t CLIP = 160;
	// How many lines from the top are looked at for the non-blank ones.
	static constexpr int LINES_LOOKED_AT = 20;
	// How many bytes from the top they start in.
	static constexpr std::size_t BYTES_LOOKED_AT = 65536;

	// The noResult of a search of source that found nothing, with the sample under it; the sentence alone when the
	// input held no line.
	static int noResult(const std::string& sentence, const std::string& source, const Strings& sample);
	// The noResult of a search that found nothing, with the first lines of the first file it searched.
	static int noResultInFile(const std::string& sentence, const std::string& path);
	// "first lines of logs/web-1.log, to fit the pattern to:"
	static std::string label(const std::string& source);

	static Strings ofFile(const std::string& path);
	// Reads no more than the top of the stream.
	static Strings of(byteStream& stream);
};
