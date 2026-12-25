#include "fileStretch.h"

#include "fail.h"
#include "files.h"
#include "parallelWork.h"

#include <algorithm>
#include <limits>
#include <mutex>
#include <vector>

namespace {
	constexpr long long STRETCH_BYTES = 262144;
	// What is read past a stretch at first to find the end of its last line.
	constexpr long long FIRST_OVERRUN = 4096;
	// What is read before a stretch. One byte tells whether a line starts at its very beginning.
	constexpr long long LEAD_BYTES = 1024;

	// The bytes from one offset to another; nothing when they cannot be read or the file does not hold them all, with
	// the reason in files::lastProblem().
	std::optional<std::string> bytesBetween(const std::string& path, long long from, long long end) {
		const std::size_t length = static_cast<std::size_t>(end - from);
		std::optional<std::string> bytes = files::readPart(path, from, length);
		if(!bytes) return std::nullopt;
		if(bytes->size() == length) return bytes;
		files::setProblem("it changed while it was read");
		return std::nullopt;
	}

	// Where the line that runs on past from ends, its newline included.
	std::optional<long long> lineEndAfter(const std::string& path, long long from, long long size) {
		long long length = FIRST_OVERRUN;
		while(from < size) {
			const std::optional<std::string> next = bytesBetween(path, from, std::min(size, from + length));
			if(!next) return std::nullopt;
			const std::size_t newline = next->find('\n');
			if(newline != text::npos) return from + static_cast<long long>(newline) + 1;
			from += static_cast<long long>(next->size());
			length = STRETCH_BYTES;
		}
		return size;
	}

	// The text that starts at this offset with its bytes up to end added.
	std::optional<std::string> continuedTo(const std::string& path, long long end, long long start, std::string text) {
		const long long held = start + static_cast<long long>(text.size());
		// Many are read again with the text in one piece, since to add them would hold them twice.
		if(end - held > STRETCH_BYTES) return bytesBetween(path, start, end);
		const std::optional<std::string> rest = bytesBetween(path, held, end);
		if(!rest) return std::nullopt;
		return std::move(text) + *rest;
	}
}

std::size_t fileStretch::countIn(long long size) {
	return static_cast<std::size_t>((size + STRETCH_BYTES - 1) / STRETCH_BYTES);
}

std::optional<fileStretch::lines> fileStretch::read(const std::string& path, std::size_t stretch, long long size,
	long long mostOverrun) {
	const long long from = static_cast<long long>(stretch) * STRETCH_BYTES;
	const long long end = std::min(size, from + STRETCH_BYTES);
	const long long lead = std::min(from, LEAD_BYTES);
	std::optional<std::string> text = bytesBetween(path, from - lead, end);
	if(!text) return std::nullopt;
	std::size_t firstLine = 0;
	if(from > 0) firstLine = std::min(text->find('\n', static_cast<std::size_t>(lead - 1)), text->size() - 1) + 1;
	lines found{end, end, "", text->substr(0, firstLine)};
	text->erase(0, firstLine);
	// Where no line starts in it, the one that runs through belongs to an earlier stretch.
	if(text->empty()) return found;
	found.start = end - static_cast<long long>(text->size());
	if(text->back() != '\n') {
		const std::optional<long long> lineEnd = lineEndAfter(path, end, size);
		if(!lineEnd) return std::nullopt;
		found.end = *lineEnd;
		text = continuedTo(path, end + std::min(mostOverrun, found.end - end), found.start, std::move(*text));
		if(!text) return std::nullopt;
	}
	found.text = std::move(*text);
	return found;
}

void fileStretch::each(const std::string& path, long long size,
	const std::function<void(std::size_t, std::string)>& work, const std::function<void(std::size_t)>& join) {
	const std::size_t stretchCount = countIn(size);
	std::mutex joining;
	std::vector<bool> isWorked(stretchCount, false);
	std::size_t joined = 0;
	parallelWork::each(stretchCount, size, [&](std::size_t stretch) {
		std::optional<lines> lines = read(path, stretch, size, std::numeric_limits<long long>::max());
		if(!lines) fail("cannot read " + path + ": " + files::lastProblem());
		work(stretch, std::move(lines->text));
		const std::lock_guard<std::mutex> lock(joining);
		isWorked[stretch] = true;
		while(joined < stretchCount && isWorked[joined]) join(joined++);
		return true;
	});
}
