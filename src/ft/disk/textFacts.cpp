#include "textFacts.h"

#include "byteStream.h"
#include "decodedFile.h"
#include "encoding.h"
#include "encodingFacts.h"
#include "files.h"
#include "lineBreaks.h"
#include "process.h"
#include "text.h"
#include "wording.h"

#include <algorithm>
#include <fcntl.h>
#include <unistd.h>

namespace {
	// Past this much the facts describe the start of the file and say so.
	constexpr std::size_t READ_LIMIT = 67108864;
	// The file program can write several lines' worth about an executable or an image.
	constexpr std::size_t PROGRAM_WORDS_CLIP = 120;

	bool isHigh(char byte) {
		return (static_cast<unsigned char>(byte) & 0x80) != 0;
	}

	// What the file program makes of it (ELF executable, PNG image, ...), or "data" without it. It gets the file
	// opened, as it does not follow a link given by name, and /proc/self is another process there.
	std::string fileProgramSays(const std::string& path) {
		if(process::find("file").empty()) return "data";
		const int opened = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
		if(opened < 0) return "data";
		const process::result run = process::run({.command = {"file", "-b", "-"}, .inputFile = opened});
		::close(opened);
		const std::string said = text::trim(run.output);
		if(run.exit != 0 || said.empty()) return "data";
		return utf8Text::clipped(said, PROGRAM_WORDS_CLIP);
	}

	// "UTF-16 little-endian" for UTF-16LE.
	std::string wideName(const std::string& charset) {
		const std::string name = charset.substr(0, charset.size() - 2);
		if(text::endsWith(charset, "LE")) return name + " little-endian";
		return name + " big-endian";
	}

	// Whether text given in pieces is UTF-8. A character split across two pieces is held back and checked
	// with the next one.
	class utf8Check {
	public:
		void add(std::string_view piece) {
			if(pending.empty() && std::none_of(piece.begin(), piece.end(), isHigh)) return;
			hasHigh = true;
			if(!isValid) return;
			pending += piece;
			std::size_t cut = pending.size();
			if(isHigh(pending.back())) cut = utf8Text::charStart(pending, cut - 1);
			isValid = encoding::isUtf8(std::string_view(pending).substr(0, cut));
			pending.erase(0, cut);
		}

		// The text goes on past the last piece, so what is held back of it is no fault.
		void endEarly() {
			pending.clear();
		}

		std::string encodingName() const {
			if(!hasHigh) return "ASCII";
			if(isValid && encoding::isUtf8(pending)) return "UTF-8";
			return "not UTF-8 (likely Latin-1 or Windows-1252)";
		}

	private:
		std::string pending;
		bool isValid = true;
		bool hasHigh = false;
	};

	// The name for a text after a byte order mark, by what the check of its bytes found.
	std::string markedName(const std::string& found) {
		if(found == "UTF-8") return "UTF-8 with a byte order mark";
		return "a UTF-8 byte order mark, but bytes after it that are not UTF-8";
	}
}

textFacts textFacts::read(const std::string& path, long long size) {
	textFacts facts;
	const std::unique_ptr<byteStream> stream = byteStream::ofFile(path);
	if(!stream) {
		facts.words = "not readable: " + files::lastProblem();
		facts.couldRead = false;
		return facts;
	}
	const std::string start = stream->read(decodedFile::SNIFF_BYTES);
	const std::string wideCharset = encodingFacts::wideMarkIn(start);
	if(start.empty()) {
		facts.words = "empty";
		facts.holdsText = true;
	} else if(!wideCharset.empty()) {
		facts.words = "text, " + wideName(wideCharset);
		facts.holdsText = true;
	} else if(decodedFile::looksBinary(start)) {
		facts.words = "binary: " + fileProgramSays(path);
	} else {
		facts.readText(*stream, start, size);
	}
	return facts;
}

void textFacts::readText(byteStream& stream, std::string_view start, long long size) {
	holdsText = true;
	utf8Check characters;
	lineBreaks breaks;
	std::size_t read = 0;
	std::string_view piece = start;
	while(!piece.empty()) {
		characters.add(piece);
		breaks.add(piece);
		read += piece.size();
		piece = stream.chunk().substr(0, READ_LIMIT - read);
	}
	const long long bytesRead = static_cast<long long>(read);
	if(bytesRead < size) characters.endEarly();
	lineCount = breaks.total();
	std::string ending = "ends with a newline";
	if(!breaks.endsWithBreak()) {
		lineCount++;
		ending = "no final newline";
	}
	std::string encodingName = characters.encodingName();
	if(text::startsWith(start, encoding::BYTE_ORDER_MARK)) encodingName = markedName(encodingName);
	words = text::join(", ", {"text", encodingName, breaks.described(), ending,
		quantity::readable(lineCount, "line", "lines")});
	if(bytesRead < size) words += " in the first " + byteSize::label(bytesRead) + " read";
}
