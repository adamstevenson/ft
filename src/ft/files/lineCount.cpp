#include "lineCount.h"

#include "byteStream.h"
#include "decodedFile.h"
#include "encodingFacts.h"

#include <algorithm>

namespace {
	// A multiple of the widest character, so that none lies across two pieces.
	constexpr std::size_t PIECE_BYTES = 262144;

	// The bytes of a line break in a file that starts so, those of UTF-16 and UTF-32 with their zeros; nothing for a
	// binary file.
	std::optional<std::string> lineBreakIn(std::string_view start) {
		const std::string head(start.substr(0, decodedFile::SNIFF_BYTES));
		if(decodedFile::looksBinary(encodingFacts::readableText(head))) return std::nullopt;
		const std::string wide = encodingFacts::wideMarkIn(head);
		if(wide.empty()) return "\n";
		std::size_t width = 2;
		if(wide.starts_with("UTF-32")) width = 4;
		std::string lineBreak(width, '\0');
		if(wide.ends_with("LE")) {
			lineBreak.front() = '\n';
		} else {
			lineBreak.back() = '\n';
		}
		return lineBreak;
	}

	long long breaksIn(std::string_view text, std::string_view lineBreak) {
		if(lineBreak.size() == 1) return std::count(text.begin(), text.end(), lineBreak.front());
		const std::size_t width = lineBreak.size();
		const std::size_t length = text.size();
		long long breaks = 0;
		for(std::size_t at = 0; at < length; at += width) {
			if(text.substr(at, width) == lineBreak) breaks++;
		}
		return breaks;
	}
}

std::optional<long long> lineCount::of(const std::string& path) {
	const std::unique_ptr<byteStream> stream = byteStream::ofFile(path);
	if(!stream) return std::nullopt;
	std::string piece = stream->read(PIECE_BYTES);
	const std::optional<std::string> lineBreak = lineBreakIn(piece);
	if(!lineBreak) return std::nullopt;
	std::string_view text = piece;
	// A byte order mark is as wide as a character, and alone it is no line.
	if(lineBreak->size() > 1) text.remove_prefix(lineBreak->size());
	long long lines = 0;
	bool endsInLine = false;
	while(!text.empty()) {
		lines += breaksIn(text, *lineBreak);
		endsInLine = !text.ends_with(*lineBreak);
		piece.clear();
		stream->read(PIECE_BYTES, piece);
		text = piece;
	}
	if(!stream->isSound()) return std::nullopt;
	if(endsInLine) lines++;
	return lines;
}
