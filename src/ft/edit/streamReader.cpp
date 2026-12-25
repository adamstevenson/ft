#include "streamReader.h"

#include "fail.h"
#include "files.h"
#include "streamWriter.h"
#include "text.h"

streamReader::streamReader(std::unique_ptr<byteStream> opened, const std::string& from)
	: stream(std::move(opened)), path(from) {
	if(!stream) fail("cannot read: " + path + ": " + files::lastProblem());
}

streamReader streamReader::ofFile(const std::string& path) {
	return streamReader(byteStream::ofFile(path), path);
}

std::optional<streamReader::line> streamReader::nextLine() {
	std::string_view raw;
	if(!stream->nextLine(raw)) {
		requireSound();
		return std::nullopt;
	}
	lineNumber++;
	std::size_t terminatorSize = 0;
	if(text::endsWith(raw, "\n")) terminatorSize = 1;
	if(text::endsWith(raw, "\r\n")) terminatorSize = 2;
	endedWithTerminator = terminatorSize > 0;
	const std::size_t contentSize = raw.size() - terminatorSize;
	return line{raw.substr(0, contentSize), raw.substr(contentSize)};
}

void streamReader::drainInto(streamWriter& writer) {
	writer.absorbStream(*stream);
	requireSound();
}

// A read that failed looks like the end of the file, and an edit that took it for one would cut the file short.
void streamReader::requireSound() const {
	if(!stream->isSound()) fail("cannot read: " + path + ": " + files::lastProblem());
}
