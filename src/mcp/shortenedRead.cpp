#include "shortenedRead.h"

#include "byteStream.h"
#include "fail.h"
#include "ftCall.h"
#include "legacyCharset.h"
#include "levelTally.h"
#include "logLevels.h"
#include "regex.h"
#include "replyBudget.h"
#include "showTool.h"
#include "wording.h"

#include <algorithm>

namespace {
	const std::string NUMBERED = "~^\\d+:~";
	const std::string BYTES_READ = "~\\bbytes (\\d+)-(\\d+) of \\d~";
	// The room kept for the note on what was left out.
	constexpr std::size_t NOTE_BYTES = 200;
	constexpr std::size_t LEAST_BYTES = 200;
	// A row of a hex dump, and the bytes it shows.
	constexpr std::size_t HEX_ROW_WIDTH = 80;
	constexpr std::size_t HEX_ROW_BYTES = 16;
	// The declarations take at most this part of the room.
	constexpr std::size_t MAP_SHARE = 3;
	// What ft show puts between the part of a line it shows and how much it left out.
	const std::string LINE_CUT = "… [+";
	const std::string CUT_END = "]";
	// How a header names the levels of a log's entries.
	const std::string HAS_LEVELS = "~; \\d+ [A-Z]~";
	constexpr std::size_t LONGEST_CHARACTER = 4;

	// The rows of a map from below this line on, as many as fit.
	std::string rowsBelow(const std::string& map, long long line, std::size_t room) {
		std::string rows;
		long long left = 0;
		for(const std::string& row : text::split("\n", map)) {
			if(text::toInteger(text::trimLeft(row)) <= line) continue;
			if(left > 0 || rows.size() + row.size() > room) {
				left++;
			} else {
				rows += row + "\n";
			}
		}
		if(rows.empty()) return "";
		if(left > 0) rows += "… and " + std::to_string(left) + " more; map=true lists them all\n";
		return "declarations further down:\n" + rows;
	}

	// The offset at which a line begins in the file; nothing when the file as it is stored holds other bytes there, as a
	// compressed one does or one in another charset.
	std::optional<long long> startOfLine(const std::string& path, long long number, std::string_view content) {
		const std::unique_ptr<byteStream> stored = byteStream::ofFile(path);
		if(!stored) return std::nullopt;
		std::string_view line;
		for(long long before = 1; before < number; before++) {
			if(!stored->nextLine(line)) return std::nullopt;
		}
		const long long start = stored->position();
		if(!stored->nextLine(line) || !line.starts_with(content)) return std::nullopt;
		return start;
	}

	// What a header says of the levels of a log's entries in the first count of these lines, each behind its number.
	std::string levelsIn(const Strings& lines, std::size_t count) {
		levelTally tally;
		for(std::size_t index = 0; index < count; index++) {
			const std::string_view line = lines[index];
			tally.add(line.substr(line.find(':') + 1), text::toInteger(line));
		}
		if(tally.total() < logLevels::MIN_ENTRIES) return "";
		return "; " + tally.countsWithWorstLinesText();
	}

	// The header of a read of some lines or bytes, "lines 1-900 of 900 (end of file)", for those to an earlier end.
	std::string headerTo(const std::string& header, const std::string& unit, long long first, long long last,
		long long end) {
		if(end == last) return header;
		const std::string start = unit + " " + std::to_string(first) + "-";
		const std::string asked = "~\\b" + start + std::to_string(last) + "( of \\d+)(?: \\(end of file\\))?~";
		long long count = 0;
		const std::string shorter = regex::replace(asked, start + std::to_string(end) + "${1}", header, 1, &count);
		if(count == 0) fail("the header names no " + start + std::to_string(last) + ": " + header);
		return shorter;
	}
}

// The file may have been moved or changed since it was read, so what is shown comes from the answer.
ftResult shortenedRead::within(std::size_t bytes) const {
	ftResult shorter;
	const std::optional<ftError> failure = failureOf([&]() { shorter = partWithin(bytes); });
	if(failure) return replyBudget::firstLines(whole, bytes);
	return shorter;
}

ftResult shortenedRead::partWithin(std::size_t bytes) const {
	const std::size_t besides = whole.text().size() - std::min(whole.text().size(), whole.body.size()) + NOTE_BYTES;
	const std::size_t room = std::max(LEAST_BYTES, bytes - std::min(bytes, besides));
	// Bytes may begin as a numbered line does, so the verdict is asked before the body.
	const std::optional<regex::match> read = regex::first(BYTES_READ, whole.verdict);
	if(read && arguments["hex"].truthy()) {
		return rowsWithin(room, text::toInteger((*read)[1]), text::toInteger((*read)[2]));
	}
	if(read) return bytesWithin(room, text::toInteger((*read)[1]), text::toInteger((*read)[2]));
	if(regex::matches(NUMBERED, whole.body)) return linesWithin(room);
	return replyBudget::firstLines(whole, bytes);
}

ftResult shortenedRead::linesWithin(std::size_t room) const {
	const Strings lines = text::split("\n", text::trimRight(whole.body, "\n"));
	std::string map;
	if(showTool::isWholeRead(arguments)) map = declarations();
	const std::size_t mapRoom = std::min(room / MAP_SHARE, map.size());
	const std::size_t lineCount = lines.size();
	const std::string shown = cutLine(lines[0], room);
	std::size_t used = shown.size();
	std::size_t count = 1;
	while(count < lineCount && used + lines[count].size() + 1 <= room - mapRoom) {
		used += lines[count].size() + 1;
		count++;
	}
	const long long first = text::toInteger(lines[0]);
	const long long last = first + static_cast<long long>(count) - 1;
	const long long lastAsked = first + static_cast<long long>(lineCount) - 1;
	std::string body = shown + "\n";
	for(std::size_t index = 1; index < count; index++) body += lines[index] + "\n";
	body += rowsBelow(map, last, std::min(mapRoom, room - std::min(room, used)));
	ftResult shorter = part(headerTo(headerOfLines(lines, count), "lines", first, lastAsked, last), body);
	if(shown != lines[0]) shorter.notes.push_back(cutLineWords(lines[0], shown));
	if(count < lineCount) shorter.notes.push_back(readOnWords(last, lastAsked));
	return shorter;
}

std::string shortenedRead::headerOfLines(const Strings& lines, std::size_t count) const {
	std::string header = whole.verdict;
	if(count == lines.size() || !regex::matches(HAS_LEVELS, header)) return header;
	const std::string levels = levelsIn(lines, lines.size());
	if(levels.empty() || !text::endsWith(header, levels)) return header;
	header.resize(header.size() - levels.size());
	return header + levelsIn(lines, count);
}

std::string shortenedRead::cutLine(const std::string& line, std::size_t room) const {
	if(line.size() <= room) return line;
	const std::size_t numbering = line.find(':') + 1;
	std::string content = line.substr(numbering);
	// The data holds the line without the mark, when the read has cut it already.
	const std::string held = whole.data.substr(0, whole.data.find('\n'));
	const std::string mark = held + LINE_CUT;
	long long lost = 0;
	if(text::startsWith(content, mark) && text::endsWith(content, CUT_END)) {
		lost = byteSize::parse(content.substr(mark.size(), content.size() - mark.size() - CUT_END.size()), "a cut line");
		content = held;
	}
	if(content.size() <= room) return line;
	const std::size_t kept = utf8Text::charStart(content, room);
	lost += static_cast<long long>(content.size() - kept);
	return line.substr(0, numbering + kept) + LINE_CUT + byteSize::label(lost) + CUT_END;
}

ftResult shortenedRead::rowsWithin(std::size_t room, long long first, long long last) const {
	const Strings rows = text::split("\n", text::trimRight(whole.body, "\n"));
	const std::size_t count = std::max(std::size_t{1}, room / HEX_ROW_WIDTH);
	if(count >= rows.size()) return part(whole.verdict, whole.body);
	std::string body;
	for(std::size_t index = 0; index < count; index++) body += rows[index] + "\n";
	ftResult shorter = bytesTo(first, first + static_cast<long long>(count * HEX_ROW_BYTES) - 1, last, body);
	// The one of a long dump names a later range to go on from.
	std::erase_if(shorter.notes, [](const std::string& note) { return text::contains(note, "more bytes; bytes="); });
	return shorter;
}

ftResult shortenedRead::bytesWithin(std::size_t room, long long first, long long last) const {
	if(last - first < static_cast<long long>(room)) return part(whole.verdict, whole.body);
	std::size_t shown = utf8Text::charStart(whole.body, room);
	// Bytes that are no text have no place between two characters.
	if(shown == 0 || room - shown >= LONGEST_CHARACTER) shown = room;
	return bytesTo(first, first + static_cast<long long>(shown) - 1, last, whole.body.substr(0, shown) + "\n");
}

ftResult shortenedRead::bytesTo(long long first, long long end, long long last, const std::string& body) const {
	ftResult shorter = part(headerTo(whole.verdict, "bytes", first, last, end), body);
	shorter.notes.push_back("only these bytes fit in this answer; bytes=\"" + std::to_string(end + 1) + "-"
		+ std::to_string(last) + "\" reads on");
	return shorter;
}

ftResult shortenedRead::part(const std::string& header, const std::string& body) const {
	ftResult shorter = whole;
	shorter.verdict = header;
	shorter.body = body;
	shorter.within = nullptr;
	return shorter;
}

std::string shortenedRead::cutLineWords(const std::string& line, const std::string& shown) const {
	const long long number = text::toInteger(line);
	const std::string words = "line " + std::to_string(number) + " was cut to fit in this answer";
	const std::size_t numbering = line.find(':') + 1;
	const std::size_t cut = shown.rfind(LINE_CUT);
	// bytes= counts those of the decoded text, which are others than the stored ones.
	const bool isDecoded = text::contains(whole.verdict, legacyCharset::howRead(""));
	if(cut == text::npos || isDecoded) return words;
	const std::optional<long long> start = startOfLine(path, number, std::string_view(line).substr(numbering));
	if(!start) return words;
	const long long next = *start + static_cast<long long>(cut - numbering) + 1;
	const long long last = *start + static_cast<long long>(line.size() - numbering);
	return words + "; bytes=\"" + std::to_string(next) + "-" + std::to_string(last) + "\" reads the rest of it";
}

std::string shortenedRead::readOnWords(long long shownTo, long long lastAsked) const {
	std::string next = "start=" + std::to_string(shownTo + 1);
	if(!showTool::isWholeRead(arguments)) next += " end=" + std::to_string(lastAsked);
	return "only the lines to " + std::to_string(shownTo) + " fit in this answer; " + next + " reads on";
}

std::string shortenedRead::declarations() const {
	ftResult outline;
	const std::optional<ftError> failure =
		failureOf([&]() { outline = ftCall::recorded(shownBase, {"outline", path}); });
	if(failure || outline.exit != 0) return "";
	return outline.body;
}
