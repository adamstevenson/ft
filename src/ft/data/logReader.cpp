#include "logReader.h"

#include "decodedFile.h"
#include "fail.h"
#include "files.h"
#include "logLevels.h"
#include "regex.h"
#include "shownPath.h"

#include <algorithm>
#include <deque>

namespace {
	constexpr long long CHUNK = 65536;
	// A first read with a pattern searches this much of the end of the file for its matches.
	constexpr long long FIRST_SCAN_BYTES = 16777216;
	// Lines are numbered only when no more than this comes before them, since numbering reads it all.
	constexpr long long NUMBERED_BYTES = 268435456;
	constexpr long long REMEMBERED_BYTES = 256;
}

logReader::logReader(const std::string& path, const std::string& pattern)
	: path(path), pattern(pattern), byteCount(files::size(path)) {
	const std::optional<struct stat> status = files::status(path);
	if(status) fileInode = static_cast<long long>(status->st_ino);
	// A file of /proc has content and no size.
	if(byteCount > 0 && decodedFile::encodingOf(path).empty()) {
		stream = decodedFile::open(path);
	} else {
		std::string decoded = decodedFile::text(path);
		byteCount = static_cast<long long>(decoded.size());
		stream = byteStream::ofText(std::move(decoded));
	}
	long long position = byteCount;
	while(position > 0 && completeEnd == 0) {
		const long long length = std::min(CHUNK, position);
		position -= length;
		const std::size_t newline = readAt(position, length).rfind('\n');
		if(newline != text::npos) completeEnd = position + static_cast<long long>(newline) + 1;
	}
}

void logReader::moveTo(long long offset) {
	if(!stream->moveTo(offset)) failToRead();
}

void logReader::requireSound() const {
	if(!stream->isSound()) failToRead();
}

void logReader::failToRead() const {
	fail("cannot read " + shownPath::of(path) + ": " + files::lastProblem());
}

std::string logReader::readAt(long long offset, long long length) {
	moveTo(offset);
	std::string bytes = stream->read(static_cast<std::size_t>(length));
	requireSound();
	return bytes;
}

std::string logReader::endBefore(long long offset) {
	const long long start = std::max(0LL, offset - REMEMBERED_BYTES);
	return readAt(start, offset - start);
}

logReader::scan logReader::lastLines(long long count) {
	if(pattern.empty()) return linesFrom(startOfLast(count), count);
	const long long start = lineStartFrom(std::max(0LL, completeEnd - FIRST_SCAN_BYTES));
	scan read = linesFrom(start, count);
	if(start > 0 && read.matched < count) read.onlyLastBytes = FIRST_SCAN_BYTES;
	return read;
}

logReader::scan logReader::linesFrom(long long start, long long keep) {
	const long long firstNumber = numberAt(start);
	moveTo(start);
	scan read;
	std::deque<std::string> kept;
	entryMatched = false;
	std::string_view line;
	while(stream->position() < completeEnd && stream->nextLine(line)) {
		line = line.substr(0, line.find_last_not_of("\r\n") + 1);
		read.total++;
		if(!pattern.empty() && !keeps(line, read)) continue;
		read.matched++;
		long long number = 0;
		if(firstNumber > 0) number = firstNumber + read.total - 1;
		read.tally.add(line, number);
		kept.emplace_back(line);
		if(static_cast<long long>(kept.size()) > keep) kept.pop_front();
	}
	requireSound();
	read.lines.assign(std::make_move_iterator(kept.begin()), std::make_move_iterator(kept.end()));
	return read;
}

// A line the pattern keeps: one that matches, or one inside an entry whose first line matched, so a matching ERROR
// keeps its stack trace. An entry left out ends the one before it in the tally, which would take its trace for its own.
bool logReader::keeps(std::string_view line, scan& read) {
	const bool matches = regex::matches(pattern, line);
	if(regex::lastFailed()) read.unchecked++;
	if(logLevels::startsEntry(line)) {
		entryMatched = matches;
		if(!matches) read.tally.closeEntry();
	}
	return matches || entryMatched;
}

// The number of the line that starts at the offset, or 0 when more than NUMBERED_BYTES come before it.
long long logReader::numberAt(long long offset) {
	if(offset > NUMBERED_BYTES) return 0;
	moveTo(0);
	long long number = 1;
	long long left = offset;
	while(left > 0) {
		const std::string_view chunk = stream->chunk().substr(0, static_cast<std::size_t>(left));
		if(chunk.empty()) break;
		number += std::count(chunk.begin(), chunk.end(), '\n');
		left -= static_cast<long long>(chunk.size());
	}
	requireSound();
	return number;
}

// Where the last count complete lines start, found from the end so a large log is not read whole: just past the
// newline before them.
long long logReader::startOfLast(long long count) {
	long long needed = count + 1;
	long long position = completeEnd;
	while(position > 0) {
		const long long length = std::min(CHUNK, position);
		position -= length;
		const std::string chunk = readAt(position, length);
		std::size_t newline = chunk.rfind('\n');
		while(newline != std::string::npos) {
			needed--;
			if(needed == 0) return position + static_cast<long long>(newline) + 1;
			if(newline == 0) break;
			newline = chunk.rfind('\n', newline - 1);
		}
	}
	return 0;
}

// The offset itself when a line starts there, else the start of the next line.
long long logReader::lineStartFrom(long long offset) {
	if(offset == 0) return 0;
	std::string_view line;
	moveTo(offset - 1);
	stream->nextLine(line);
	requireSound();
	return stream->position();
}
