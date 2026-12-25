#include "shortenedRead.h"

#include "byteStream.h"
#include "dataPreview.h"
#include "files.h"
#include "ftCall.h"
#include "givenValue.h"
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
}

ftResult shortenedRead::within(std::size_t bytes) const {
	const std::size_t besides = whole.text().size() - std::min(whole.text().size(), whole.body.size()) + NOTE_BYTES;
	const std::size_t room = std::max(LEAST_BYTES, bytes - std::min(bytes, besides));
	// Bytes may begin as a numbered line does, so the verdict is asked before the body.
	const std::optional<regex::match> read = regex::first(BYTES_READ, whole.verdict);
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
	std::size_t used = lines[0].size();
	std::size_t count = 1;
	while(count < lineCount && used + lines[count].size() + 1 <= room - mapRoom) {
		used += lines[count].size() + 1;
		count++;
	}
	const long long first = text::toInteger(lines[0]);
	const long long last = first + static_cast<long long>(count) - 1;
	Strings command = {"show"};
	givenValue::append(command, clipFlags(lines[0].size(), room));
	givenValue::append(command, {path, std::to_string(first), std::to_string(last)});
	ftResult shorter = part(command);
	const std::string shown = shorter.body.substr(0, shorter.body.find('\n'));
	if(shown != lines[0]) shorter.notes.push_back(cutLineWords(lines[0], shown));
	if(count < lineCount) shorter.notes.push_back(readOnWords(last, first + static_cast<long long>(lineCount) - 1));
	shorter.body = text::trimRight(shorter.body, "\n") + "\n" + rowsBelow(map, last, mapRoom);
	return shorter;
}

ftResult shortenedRead::bytesWithin(std::size_t room, long long first, long long last) const {
	Strings command = {"show"};
	std::size_t fitting = room;
	if(arguments["hex"].truthy()) {
		command.push_back("--hex");
		fitting = std::max(HEX_ROW_BYTES, room / HEX_ROW_WIDTH * HEX_ROW_BYTES);
	}
	const long long end = std::min(last, endOfBytes(first, fitting));
	givenValue::append(command, {"--bytes", std::to_string(first) + "-" + std::to_string(end), path});
	ftResult shorter = part(command);
	// The one of a long dump names a later range to go on from.
	std::erase_if(shorter.notes, [](const std::string& note) { return text::contains(note, "more bytes; bytes="); });
	if(end == last) return shorter;
	shorter.notes.push_back("only these bytes fit in this answer; bytes=\"" + std::to_string(end + 1) + "-"
		+ std::to_string(last) + "\" reads on");
	return shorter;
}

long long shortenedRead::endOfBytes(long long first, std::size_t count) const {
	std::size_t shown = count;
	if(!arguments["hex"].truthy()) shown = utf8Text::charStart(whole.body, count);
	// Bytes that are no text have no place between two characters.
	if(shown == 0 || count - shown >= LONGEST_CHARACTER) shown = count;
	return first + static_cast<long long>(shown) - 1;
}

ftResult shortenedRead::part(const Strings& command) const {
	ftResult shorter = ftCall::recorded(shownBase, command);
	ftCall::requireAnswer(shorter);
	shorter.notes = whole.notes;
	shorter.source = whole.source;
	return shorter;
}

// The lines are cut as the whole answer cut them, unless the first alone is too long.
Strings shortenedRead::clipFlags(std::size_t firstLine, std::size_t room) const {
	if(firstLine > room) return {"--clip", std::to_string(room)};
	if(!arguments["clip"].isNull()) return {"--clip", std::to_string(arguments["clip"].integer())};
	if(!showTool::isWholeRead(arguments) || !dataPreview::applies(path, files::size(path))) return {};
	return {"--clip", std::to_string(dataPreview::LINE_CLIP)};
}

std::string shortenedRead::cutLineWords(const std::string& line, const std::string& shown) const {
	const long long number = text::toInteger(line);
	const std::string words = "line " + std::to_string(number) + " was cut to fit in this answer";
	const std::size_t numbering = line.find(':') + 1;
	const std::size_t cut = shown.rfind(LINE_CUT);
	if(cut == text::npos) return words;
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
	const ftResult outline = ftCall::recorded(shownBase, {"outline", path});
	if(outline.exit != 0) return "";
	return outline.body;
}
