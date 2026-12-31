#include "hexDump.h"

#include "fail.h"
#include "regex.h"
#include "text.h"
#include "wording.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {
	constexpr std::string_view HEX_DIGITS = "0123456789abcdefABCDEF";
	constexpr std::string_view BLANKS = " \t\n\v\f\r";
	constexpr std::size_t SHORTEST_OFFSET = 4;
	constexpr std::size_t LONGEST_OFFSET = 16;
	constexpr std::size_t HEX_WIDTH = 2;
	constexpr std::size_t OCTET = 8;
	// What stands once for all the rows that repeat the one before.
	constexpr const char* REPEATED_ROWS = "*";
	// Two lines can stand for any number of bytes, so there is a limit for all that a dump repeats.
	constexpr std::uint64_t MOST_REPEATED_BYTES = 16777216;
	const std::string OD_ROW = "~^[0-9a-fA-F]{7}(?:\\s|$)~";
	constexpr std::string_view FIRST_HEX_OFFSET_OF_OD = "000000";

	struct dumpRow {
		std::uint64_t offset = 0;
		// The offset as it is written, which xxd -d does in decimal digits.
		std::string writtenOffset = "";
		// As they are written, with the blanks between them; none in the offset that a dump ends with.
		std::string digits = "";
		// The column of the bytes as text, with the blanks before it.
		std::string shown = "";
		bool followsRepeat = false;
		// Whether the last group stands at the right of its place, as only xxd -e writes a short one.
		bool endsAtTheRight = false;

		std::optional<std::uint64_t> offsetIn(int radix) const {
			std::uint64_t read = 0;
			const char* end = writtenOffset.data() + writtenOffset.size();
			const auto [stopped, problem] = std::from_chars(writtenOffset.data(), end, read, radix);
			if(problem != std::errc() || stopped != end) return std::nullopt;
			return read;
		}
	};

	std::string withoutBlanks(std::string_view text) {
		std::string kept(text);
		std::erase_if(kept, [](char character) { return BLANKS.find(character) != text::npos; });
		return kept;
	}

	// The pairs of hex digits that the text starts with, each after at most so many blanks.
	std::string takePairs(std::string_view& text, std::size_t mostBlanks) {
		std::size_t length = 0;
		while(true) {
			const std::size_t blanks = text::leadingRun(text.substr(length, mostBlanks), BLANKS);
			const std::string_view pair = text.substr(length + blanks, HEX_WIDTH);
			if(pair.size() < HEX_WIDTH || !text::isHexDigits(pair)) break;
			length += blanks + HEX_WIDTH;
		}
		const std::string taken = text::trim(text.substr(0, length));
		text.remove_prefix(length);
		return taken;
	}

	// What xxd shows beside these digits.
	std::string textOf(std::string_view digits, std::size_t width, int radix) {
		std::string shown;
		for(; digits.size() >= width; digits.remove_prefix(width)) {
			unsigned char byte = 0;
			std::from_chars(digits.data(), digits.data() + width, byte, radix);
			if(byte < ' ' || byte > '~') byte = '.';
			shown += static_cast<char>(byte);
		}
		return text::trimRight(shown);
	}

	// Whether the text beside a row is that of these hex digits; false for blanks, which tell nothing.
	bool isShownAs(const std::string& digits, std::string_view shown) {
		const std::string text = text::trim(textOf(digits, HEX_WIDTH, 16));
		return !text.empty() && text::trimmed(shown) == text;
	}

	// The digits with the bytes of each group in the other order, as xxd -e writes them.
	std::string turnedGroups(const std::string& digits) {
		std::string turned;
		for(const std::string& group : text::split(" ", digits)) {
			for(std::size_t end = group.size(); end >= HEX_WIDTH; end -= HEX_WIDTH) {
				turned.append(group, end - HEX_WIDTH, HEX_WIDTH);
			}
		}
		return turned;
	}

	// "6c6c6568     0a6f  hello.": takes the short group that xxd -e ends with, when the text beside it bears it out.
	void takeShortGroup(dumpRow& row) {
		const std::string_view rest = row.shown;
		std::size_t missing = text::leadingRun(rest, " ");
		const std::size_t length = text::leadingRun(rest.substr(missing), HEX_DIGITS);
		const std::string group(rest.substr(missing, length));
		const std::string_view shown = rest.substr(missing + length);
		if(missing == 0 || length == 0 || length % HEX_WIDTH != 0 || !shown.starts_with("  ")) return;
		std::string digits = group;
		if(!row.digits.empty()) {
			// One blank parts the groups.
			missing--;
			if(missing + length != std::min(row.digits.find(' '), row.digits.size())) return;
			digits = row.digits + " " + group;
		}
		if(missing == 0 || missing % HEX_WIDTH != 0 || !isShownAs(turnedGroups(digits), shown)) return;
		row.digits = digits;
		row.shown = std::string(shown);
		row.endsAtTheRight = true;
	}

	// "00000000: 6865 6c6c 6f  hello" of xxd, and "00000000  68 65 6c 6c 6f  |hello|" of hexdump -C.
	std::optional<dumpRow> rowIn(std::string_view line) {
		std::string_view rest = text::trimmed(line, BLANKS);
		const std::size_t width = text::leadingRun(rest, HEX_DIGITS);
		if(width < SHORTEST_OFFSET || width > LONGEST_OFFSET) return std::nullopt;
		dumpRow row;
		row.writtenOffset = std::string(rest.substr(0, width));
		row.offset = row.offsetIn(16).value_or(0);
		rest.remove_prefix(width);
		if(rest.empty()) return row;
		const bool isOfXxd = rest[0] == ':';
		if(isOfXxd) rest.remove_prefix(1);
		std::size_t between = 2;
		if(isOfXxd) between = 1;
		if(text::leadingRun(rest.substr(0, between), BLANKS) < between) return std::nullopt;
		rest.remove_prefix(between);
		row.digits = takePairs(rest, between);
		row.shown = rest;
		if(isOfXxd) takeShortGroup(row);
		if(row.digits.empty()) return std::nullopt;
		const std::string_view column = text::trimmed(rest, BLANKS);
		const std::size_t blanks = rest.size() - column.size();
		if(isOfXxd && !rest.empty() && blanks < 2) return std::nullopt;
		const bool isInBars = column.size() > 1 && column.front() == '|' && column.back() == '|';
		if(!isOfXxd && (blanks == 0 || !isInBars)) return std::nullopt;
		return row;
	}

	// None for a text that is no dump.
	std::vector<dumpRow> rowsOf(const std::string& text) {
		std::vector<dumpRow> rows;
		bool isRepeating = false;
		for(const std::string& line : textLines::of(text)) {
			if(!rows.empty() && text::trim(line) == REPEATED_ROWS) {
				isRepeating = true;
				continue;
			}
			std::optional<dumpRow> row = rowIn(line);
			if(!row || (rows.empty() && row->digits.empty())) return {};
			row->followsRepeat = isRepeating;
			isRepeating = false;
			rows.push_back(std::move(*row));
		}
		if(isRepeating) return {};
		return rows;
	}

	// Whether the digits stand in groups of eight that are all 0 or 1.
	bool isInOctets(const std::string& digits) {
		const Strings groups = text::split(" ", digits);
		return std::ranges::all_of(groups, [](const std::string& group) {
			return group.size() == OCTET && group.find_first_not_of("01") == text::npos;
		});
	}

	// Whether a row of octets holds bits, by its text or the offset of the next row; nothing where neither tells.
	std::optional<bool> holdsBits(const dumpRow& row, const dumpRow* next) {
		const std::string digits = withoutBlanks(row.digits);
		const std::size_t groups = digits.size() / OCTET;
		const std::size_t bytesInHex = digits.size() / HEX_WIDTH;
		// No byte of the hex digits 0 and 1 alone is a character that is shown.
		if(text::endsWith(row.shown, std::string(bytesInHex, '.'))) return false;
		const std::string bitsShown = textOf(digits, OCTET, 2);
		if(!bitsShown.empty() && text::endsWith(row.shown, bitsShown)) return true;
		if(next == nullptr || next->followsRepeat) return std::nullopt;
		for(const int radix : {16, 10}) {
			const std::optional<std::uint64_t> from = row.offsetIn(radix);
			const std::optional<std::uint64_t> to = next->offsetIn(radix);
			if(!from || !to) continue;
			if(*to - *from == groups) return true;
			if(*to - *from == bytesInHex) return false;
		}
		return std::nullopt;
	}

	// xxd -b and xxd -g4 of bytes such as zeros write the same digits.
	bool areBits(const std::vector<dumpRow>& rows) {
		for(const dumpRow& row : rows) {
			if(!row.digits.empty() && !isInOctets(row.digits)) return false;
		}
		const std::size_t count = rows.size();
		for(std::size_t at = 0; at < count; at++) {
			if(rows[at].digits.empty()) continue;
			const dumpRow* next = nullptr;
			if(at + 1 < count) next = &rows[at + 1];
			const std::optional<bool> told = holdsBits(rows[at], next);
			if(told) return *told;
		}
		fail("this dump may hold bits or hex digits: it has no text beside them that tells which");
	}

	// Whether the groups are written back to front, as xxd -e does: when only so the text beside them fits.
	bool areTurned(const std::vector<dumpRow>& rows) {
		bool isTold = false;
		for(const dumpRow& row : rows) {
			if(row.endsAtTheRight) return true;
			const bool fitsAsWritten = isShownAs(withoutBlanks(row.digits), row.shown);
			const bool fitsTurned = isShownAs(turnedGroups(row.digits), row.shown);
			if(fitsAsWritten && !fitsTurned) return false;
			if(fitsTurned && !fitsAsWritten) isTold = true;
		}
		return isTold;
	}

	std::uint64_t bytesIn(const dumpRow& row, std::size_t width) {
		return withoutBlanks(row.digits).size() / width;
	}

	// The first row whose offset, read in this radix, is not where the row before it ends, or no whole number of repeats
	// behind that; 0 when all follow.
	std::size_t strayRow(const std::vector<dumpRow>& rows, std::size_t width, int radix) {
		const std::size_t count = rows.size();
		for(std::size_t at = 1; at < count; at++) {
			const std::optional<std::uint64_t> from = rows[at - 1].offsetIn(radix);
			const std::optional<std::uint64_t> to = rows[at].offsetIn(radix);
			if(!from || !to) return at;
			const std::uint64_t bytes = bytesIn(rows[at - 1], width);
			const std::uint64_t reached = *from + bytes;
			if(*to == reached) continue;
			if(!rows[at].followsRepeat || bytes == 0 || *to < reached || (*to - reached) % bytes != 0) return at;
		}
		return 0;
	}

	// Fails for a dump that lacks rows. Its offsets are decimal numbers when they follow each other only so.
	void settleOffsets(std::vector<dumpRow>& rows, std::size_t width) {
		const std::size_t stray = strayRow(rows, width, 16);
		if(stray == 0) return;
		if(strayRow(rows, width, 10) == 0) {
			for(dumpRow& row : rows) row.offset = row.offsetIn(10).value_or(0);
			return;
		}
		// How far a * reaches is looked at when its rows are written out.
		if(rows[stray].followsRepeat) return;
		const dumpRow& before = rows[stray - 1];
		const unsigned long long reached = before.offset + bytesIn(before, width);
		fail("the offset " + rows[stray].writtenOffset + " of this dump does not follow the rows before it, which end at "
			+ text::format("%08llx", reached) + ": rows are missing, doubled or cut short");
	}

	// Joins the digits of the rows, and writes out those that a * stands for.
	class joinedRows {
	public:
		explicit joinedRows(std::size_t width) : width(width) {}

		// False when the offset after a * is none that the row before it leads to.
		bool add(const dumpRow& row) {
			if(digits.empty()) firstOffset = row.offset;
			if(row.followsRepeat && !repeatRowUpTo(row.offset)) return false;
			lastRow = withoutBlanks(row.digits);
			digits += lastRow;
			return true;
		}

		const std::string& joined() const { return digits; }

	private:
		std::size_t width;
		std::string digits;
		std::string lastRow;
		std::uint64_t firstOffset = 0;
		std::uint64_t repeatedBytes = 0;

		bool repeatRowUpTo(std::uint64_t offset) {
			const std::uint64_t reached = firstOffset + digits.size() / width;
			const std::uint64_t rowBytes = lastRow.size() / width;
			if(rowBytes == 0 || offset < reached) return false;
			const std::uint64_t missing = offset - reached;
			if(missing % rowBytes != 0 || missing > MOST_REPEATED_BYTES - repeatedBytes) return false;
			repeatedBytes += missing;
			digits += text::repeat(lastRow, static_cast<long long>(missing / rowBytes));
			return true;
		}
	};

	// The rows of od -Ax: offsets of six hex digits or more that rise from 000000, the last one alone.
	bool haveHexOffsetsOfOd(const Strings& lines) {
		const std::size_t firstWidth = text::leadingRun(lines.front(), HEX_DIGITS);
		if(std::string_view(lines.front()).substr(0, firstWidth) != FIRST_HEX_OFFSET_OF_OD) return false;
		std::optional<std::uint64_t> last;
		bool isAlone = true;
		for(const std::string& written : lines) {
			const std::string_view line = text::trimmed(written, BLANKS);
			if(line == REPEATED_ROWS) continue;
			const std::size_t width = text::leadingRun(line, HEX_DIGITS);
			if(width < FIRST_HEX_OFFSET_OF_OD.size() || width > LONGEST_OFFSET) return false;
			const std::string_view behind = line.substr(width);
			if(!behind.empty() && text::leadingRun(behind.substr(0, 1), BLANKS) == 0) return false;
			std::uint64_t offset = 0;
			std::from_chars(line.data(), line.data() + width, offset, 16);
			// Only the last offset has no bytes behind it.
			if(last && (isAlone || offset <= *last)) return false;
			isAlone = behind.empty();
			last = offset;
		}
		return isAlone;
	}
}

std::optional<hexDump::content> hexDump::readFrom(const std::string& text) {
	std::vector<dumpRow> rows = rowsOf(text);
	if(rows.empty()) return std::nullopt;
	std::size_t width = HEX_WIDTH;
	int radix = 16;
	if(areBits(rows)) {
		width = OCTET;
		radix = 2;
	} else if(areTurned(rows)) {
		for(dumpRow& row : rows) row.digits = turnedGroups(row.digits);
	}
	settleOffsets(rows, width);
	joinedRows bytes(width);
	for(const dumpRow& row : rows) {
		if(!bytes.add(row)) return std::nullopt;
	}
	return content{bytes.joined(), width, radix};
}

bool hexDump::isOfOd(const std::string& text) {
	const Strings lines = textLines::of(text);
	if(lines.size() < 2) return false;
	return haveHexOffsetsOfOd(lines) || std::ranges::all_of(lines, [](const std::string& line) {
		return text::trim(line) == REPEATED_ROWS || regex::matches(OD_ROW, line);
	});
}
