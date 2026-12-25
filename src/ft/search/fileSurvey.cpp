#include "fileSurvey.h"

#include "encoding.h"
#include "encodingFacts.h"
#include "files.h"
#include "fileStretch.h"
#include "parallelWork.h"

#include <algorithm>

namespace {
	// The offset past this many line endings from here on, text::npos when there are fewer.
	std::size_t afterLines(const std::string& text, std::size_t at, long long count) {
		for(long long line = 0; line < count; line++) {
			const std::size_t newline = text.find('\n', at);
			if(newline == text::npos) return text::npos;
			at = newline + 1;
		}
		return at;
	}

	// "\n" or "\r\n", '' for a last line that has none.
	std::string endingBefore(const std::string& path, long long end) {
		const std::string last = files::readPart(path, end - 2, 2).value_or("");
		if(last == "\r\n") return last;
		if(last.ends_with('\n')) return "\n";
		return "";
	}
}

headerFacts headerFacts::of(std::string_view text) {
	headerFacts facts;
	facts.whitespace.addLinesOf(text);
	facts.byteCount = static_cast<long long>(text.size());
	facts.hasFinalNewline = text.empty() || text.back() == '\n';
	facts.token = secretRules::firstToken(text);
	return facts;
}

void headerFacts::append(const headerFacts& later) {
	noteToken(later.token);
	if(later.byteCount == 0) return;
	whitespace.append(later.whitespace);
	byteCount += later.byteCount;
	hasFinalNewline = later.hasFinalNewline;
}

void headerFacts::noteToken(const std::optional<secretRules::token>& later) {
	if(later && (!token || later->rank < token->rank)) token = later;
}

std::optional<fileSurvey> fileSurvey::of(const std::string& path, long long size) {
	fileSurvey survey;
	survey.surveyed = path;
	survey.parts.resize(fileStretch::countIn(size));
	parallelWork::each(survey.parts.size(), size, [&](std::size_t index) {
		survey.parts[index] = partAt(path, index, size);
		return survey.parts[index].isSound;
	});
	for(part& part : survey.parts) {
		if(!part.isSound) return std::nullopt;
		part.firstLine = survey.whole.lineCount() + 1;
		survey.whole.append(part.facts);
	}
	if(survey.whole.byteCount != size) return std::nullopt;
	return survey;
}

std::optional<std::string> fileSurvey::linesText(long long first, long long last) const {
	if(last < first) return "";
	const part& from = parts[partHolding(first)];
	std::optional<std::string> text = bytesOf(from.start, parts[partHolding(last)].end);
	if(!text) return std::nullopt;
	return linesOf(std::move(*text), from, first, last);
}

std::optional<fileSurvey::lineHeads> fileSurvey::headText(long long first, long long last) const {
	if(last < first) return lineHeads{};
	const std::size_t from = partHolding(first);
	const std::size_t to = partHolding(last);
	lineHeads heads;
	for(std::size_t index = from; index <= to; index++) {
		const part& part = parts[index];
		const std::optional<std::string> text = bytesOf(part.start, part.headEnd);
		if(!text) return std::nullopt;
		heads.text += *text;
		if(part.cutLineLength == 0) continue;
		heads.text += '\n';
		heads.wholeLengths[part.lastLine()] = part.cutLineLength;
	}
	std::optional<std::string> wanted = linesOf(std::move(heads.text), parts[from], first, last);
	if(!wanted) return std::nullopt;
	heads.text = std::move(*wanted);
	return heads;
}

std::optional<std::string> fileSurvey::bytesOf(long long start, long long end) const {
	const std::size_t length = static_cast<std::size_t>(end - start);
	std::optional<std::string> bytes = files::readPart(surveyed, start, length);
	if(!bytes || bytes->size() != length) return std::nullopt;
	return bytes;
}

std::optional<std::string> fileSurvey::linesOf(std::string text, const part& from, long long first,
	long long last) const {
	const std::size_t start = afterLines(text, 0, first - from.firstLine);
	if(start == text::npos) return std::nullopt;
	const std::size_t end = afterLines(text, start, last - first + 1);
	// Only the last line of a file may lack its ending.
	if(end == text::npos && last != whole.lineCount()) return std::nullopt;
	if(end != text::npos) text.resize(end);
	text.erase(0, start);
	return text;
}

fileSurvey::part fileSurvey::partAt(const std::string& path, std::size_t stretch, long long size) {
	part part;
	std::optional<fileStretch::lines> lines = fileStretch::read(path, stretch, size, LONGEST_WHOLE_LINE);
	if(!lines) return part;
	if(lines->isCut()) lines->text.resize(encoding::wholeCharacters(lines->text).size());
	// The end of a line that an earlier part cuts is looked at here.
	const std::string_view before = encoding::wholeCharacters(lines->before);
	if(!isPlain(before, size) || !isPlain(lines->text, size)) return part;
	part.isSound = true;
	part.start = lines->start;
	part.end = lines->end;
	part.headEnd = lines->start + static_cast<long long>(lines->text.size());
	if(lines->isCut()) {
		const std::string ending = endingBefore(path, lines->end);
		const std::size_t lineStart = lines->text.rfind('\n') + 1;
		part.cutLineLength = part.end - part.start - static_cast<long long>(lineStart + ending.size());
		lines->text += ending;
	}
	part.facts = headerFacts::of(lines->text);
	part.facts.byteCount = part.end - part.start;
	part.facts.noteToken(secretRules::firstToken(before));
	return part;
}

bool fileSurvey::isPlain(std::string_view text, long long size) {
	if(!encoding::isUtf8(text)) return false;
	if(size > encodingFacts::SIZE_LIMIT) return true;
	return !text::contains(text, encoding::BYTE_ORDER_MARK)
		&& encodingFacts::ofBytes(std::string(text)).hiddenSummary().empty();
}

// Of the parts of one first line, which are those no line starts in and the one after them, the last is meant.
std::size_t fileSurvey::partHolding(long long line) const {
	const auto after = std::upper_bound(parts.begin(), parts.end(), line,
		[](long long wanted, const part& part) { return wanted < part.firstLine; });
	return static_cast<std::size_t>(after - parts.begin()) - 1;
}
