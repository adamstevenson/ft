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

	struct dumpRow {
		std::uint64_t offset = 0;
		// As they are written, with the blanks between them; none in the offset that a dump ends with.
		std::string digits = "";
		// The column of the bytes as text, with the blanks before it.
		std::string shown = "";
		bool followsRepeat = false;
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

	// "00000000: 6865 6c6c 6f  hello" of xxd, and "00000000  68 65 6c 6c 6f  |hello|" of hexdump -C.
	std::optional<dumpRow> rowIn(std::string_view line) {
		std::string_view rest = text::trimmed(line, BLANKS);
		const std::size_t width = text::leadingRun(rest, HEX_DIGITS);
		if(width < SHORTEST_OFFSET || width > LONGEST_OFFSET) return std::nullopt;
		dumpRow row;
		std::from_chars(rest.data(), rest.data() + width, row.offset, 16);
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

	// What xxd shows beside these bits.
	std::string textOfBits(std::string_view bits) {
		std::string shown;
		for(; !bits.empty(); bits.remove_prefix(OCTET)) {
			unsigned char byte = 0;
			std::from_chars(bits.data(), bits.data() + OCTET, byte, 2);
			if(byte < ' ' || byte > '~') byte = '.';
			shown += static_cast<char>(byte);
		}
		return text::trimRight(shown);
	}

	// Whether a row of octets holds bits, by its text or the offset of the next row; nothing where neither tells.
	std::optional<bool> holdsBits(const dumpRow& row, const dumpRow* next) {
		const std::string digits = withoutBlanks(row.digits);
		const std::size_t groups = digits.size() / OCTET;
		const std::size_t bytesInHex = digits.size() / HEX_WIDTH;
		// No byte of the hex digits 0 and 1 alone is a character that is shown.
		if(text::endsWith(row.shown, std::string(bytesInHex, '.'))) return false;
		const std::string bitsShown = textOfBits(digits);
		if(!bitsShown.empty() && text::endsWith(row.shown, bitsShown)) return true;
		if(next == nullptr || next->followsRepeat) return std::nullopt;
		const std::uint64_t step = next->offset - row.offset;
		if(step == groups) return true;
		if(step == bytesInHex) return false;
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
}

std::optional<hexDump::content> hexDump::readFrom(const std::string& text) {
	const std::vector<dumpRow> rows = rowsOf(text);
	if(rows.empty()) return std::nullopt;
	std::size_t width = HEX_WIDTH;
	int radix = 16;
	if(areBits(rows)) {
		width = OCTET;
		radix = 2;
	}
	joinedRows bytes(width);
	for(const dumpRow& row : rows) {
		if(!bytes.add(row)) return std::nullopt;
	}
	return content{bytes.joined(), width, radix};
}

bool hexDump::isOfOd(const std::string& text) {
	const Strings lines = textLines::of(text);
	return lines.size() > 1 && std::ranges::all_of(lines, [](const std::string& line) {
		return text::trim(line) == REPEATED_ROWS || regex::matches(OD_ROW, line);
	});
}
