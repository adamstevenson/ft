#include "absentPaths.h"
#include "argParser.h"
#include "blockResolver.h"
#include "commands.h"
#include "credentialReaders.h"
#include "crontabText.h"
#include "dataPreview.h"
#include "compression.h"
#include "decodedFile.h"
#include "encoding.h"
#include "encodingFacts.h"
#include "fail.h"
#include "fileFormats.h"
#include "fileProbe.h"
#include "files.h"
#include "fileStretch.h"
#include "fileSurvey.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "legacyCharset.h"
#include "levelTally.h"
#include "linkChain.h"
#include "logLevels.h"
#include "mixedTimeZones.h"
#include "procEntries.h"
#include "regex.h"
#include "rotatedSiblings.h"
#include "settingsDrift.h"
#include "shownPath.h"
#include "toolMentions.h"
#include "whitespaceMap.h"
#include "wording.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <map>

namespace {
	constexpr long long HEX_ROW_BYTES = 16;
	// A hex dump stops after this many rows (4KB) with a note naming the next range.
	constexpr long long HEX_DUMP_BYTES = 256 * HEX_ROW_BYTES;
	// Enough of a file's top for logLevels to tell a log.
	constexpr long long LOG_SAMPLE_LINES = 200;
	const std::string ONE_INDENT = "~^L[\\d-]+ (tabs|spaces)$~";
	const std::string BYTE_RANGE = "~^(\\d+)-(\\d+)$~";
	const std::string USAGE = "usage: ft show [--around /re/ | --from /re/ --to /re/ | --last <n> | "
		"--bytes <range>] [--hex]"
		" [--clip <n>] <file> [start] [end]";

	class showCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	// A file as it is shown: its path (a link resolved), its text, and how that text was read.
	struct shownText {
		std::string path;
		std::string content;
		// Of a UTF-16 or UTF-32 file, whose text is decoded to UTF-8 to be read.
		std::optional<encodingFacts> wide;
		// "gzip-compressed" for a file shown decompressed, else ''.
		std::string compressedAs = "";
		// The single-byte charset it was decoded from, else ''.
		std::string decodedFrom = "";
	};

	// Lines counted from 1, both ends included.
	struct lineRange {
		long long start;
		long long end;
		std::string note;
	};

	// What a header says of a read: "lines 10-20 of 52", and at its end the levels of a log's entries in them.
	struct readWords {
		std::string part;
		std::string levels = "";
	};

	struct byteRange {
		long long offset;
		long long length;
	};

	// Lines of a file, the first of them numbered.
	struct numberedLines {
		long long first;
		lineViews lines;
		// fileSurvey::lineHeads::wholeLengths of them.
		std::map<long long, long long> wholeLengths = {};

		std::string_view at(long long number) const { return lines[static_cast<std::size_t>(number - first)]; }

		long long lengthOf(long long number) const {
			const auto known = wholeLengths.find(number);
			if(known != wholeLengths.end()) return known->second;
			return static_cast<long long>(at(number).size());
		}
	};

	// How lines are cut: one of over longest bytes keeps about its first width.
	struct lineCut {
		long long longest;
		long long width;

		// A width of 0 keeps every line whole, as an anchor needs.
		static lineCut to(long long width) {
			if(width <= 0) return {std::numeric_limits<long long>::max(), 0};
			return {width, width};
		}
	};

	// One entry of reads=[...]: a file and how much of it, the same choices a single read has.
	Json readItem() {
		const Json integer = Json::object({{"type", "integer"}});
		const Json string = Json::object({{"type", "string"}});
		return Json::object({
			{"type", "object"},
			{"properties", Json::object({
				{"file", string},
				{"start", integer},
				{"end", integer},
				{"around", string},
				{"from", string},
				{"to", string},
				{"last", integer},
				{"bytes", string},
				{"clip", integer},
				{"map", Json::object({{"type", "boolean"}})},
			})},
			{"required", Json::list({"file"})},
		});
	}

	// The paths a flag lists, one per line.
	Strings pathsListed(const std::string& listed) {
		Strings paths = text::split("\n", listed);
		std::erase(paths, "");
		return paths;
	}

	// A file a process holds open, read through its /proc link, even once deleted; the note says what
	// the link reaches, since the name it shows is the process's, not the file's.
	std::string throughProcLink(const std::string& path, const linkChain& chain) {
		if(!files::isFile(path)) {
			fail(shownPath::of(path) + " is " + chain.magicWords() + ", not a file: " + chain.shownTarget());
		}
		const std::optional<std::string> content = files::read(path);
		if(!content) fail("cannot read: " + path + ": " + files::lastProblem());
		if(decodedFile::looksBinary(*content)) fail("refusing binary file: " + path);
		ftReport::note("read through " + chain.magicWords() + " -> " + chain.shownTarget());
		return *content;
	}

	shownText plainTextOf(const std::string& given) {
		shownText read;
		read.path = fileProbe::probe(given).path();
		std::optional<std::string> content = files::read(read.path);
		if(!content) fail("cannot read: " + read.path + ": " + files::lastProblem());
		read.decodedFrom = legacyCharset::of(*content);
		if(read.decodedFrom.empty()) {
			read.content = std::move(*content);
		} else {
			read.content = legacyCharset::toUtf8(*content, read.decodedFrom);
		}
		return read;
	}

	// Wide text is full of NUL bytes, so it is told apart from binary by its byte order mark before the binary check.
	shownText textOf(const std::string& given) {
		if(procEntries::applies(given)) return {given, procEntries::text(given), std::nullopt};
		if(!encodingFacts::wideMarkOf(given).empty()) {
			const encodingFacts facts = encodingFacts::ofFile(given);
			return {files::resolved(given).value_or(""), facts.toUtf8("").bytes, facts};
		}
		const std::string format = decodedFile::compressionOf(given);
		if(!format.empty()) {
			if(!decodedFile::readsAsText(given)) {
				fail("refusing binary file: " + given + " is " + format + "-compressed binary, such as a .tar"
					+ compression::suffixFor(format) + toolMentions::advice("; ft_archive lists one"));
			}
			return {files::resolved(given).value_or(""), decodedFile::text(given), std::nullopt, format + "-compressed"};
		}
		const linkChain chain = linkChain::of(given);
		if(chain.isMagic()) return {given, throughProcLink(given, chain), std::nullopt};
		return plainTextOf(given);
	}

	// What a large file read as its bytes holds, for a read of a part of it that needs none of the rest; nothing for
	// any other file or read.
	std::optional<fileSurvey> surveyOf(const parsedArguments& call) {
		const std::string& given = call.positional[0];
		const long long size = files::size(given);
		if(size < fileStretch::LEAST_FILE_BYTES) return std::nullopt;
		if(call.flags.has("--around") || call.flags.has("--from")) return std::nullopt;
		const bool isPart = call.positional.size() > 1 || call.flags.has("--last") || call.flags.has("--bytes");
		if(!isPart && !dataPreview::applies(given, size)) return std::nullopt;
		if(procEntries::applies(given) || !encodingFacts::wideMarkOf(given).empty()
			|| !decodedFile::compressionOf(given).empty() || linkChain::of(given).isMagic()) {
			return std::nullopt;
		}
		return fileSurvey::of(fileProbe::probe(given).path(), size);
	}

	// ", tabs", ", CRLF, spaces", ", no final newline, indent: L1-9 tabs · L10-12 spaces": the facts an
	// anchor needs, each said only when it is not the plain case, the indentation in one word when the
	// file keeps to one style.
	std::string briefFacts(const headerFacts& facts) {
		std::string brief;
		const std::string endings = facts.whitespace.endings();
		if(endings != "LF") brief += ", " + endings + " line endings";
		if(!facts.hasFinalNewline) brief += ", no final newline";
		const std::string regions = facts.whitespace.regionsText();
		if(regions.empty()) return brief;
		const std::optional<regex::match> style = regex::first(ONE_INDENT, regions);
		if(style) return brief + ", " + (*style)[1];
		return brief + ", indent: " + regions;
	}

	// One line: "src/a.php: lines 10-20 of 52, tabs", with what an anchor needs said only when it is not
	// the plain case (CRLF or mixed endings, no final newline, mixed indentation) and "end of file" when the
	// read reached it. --facts prints the full facts below it (endings, line count, bytes, indent regions),
	// as map=true shows them. A decoded file names its encoding, its bytes counted as the UTF-8 shown.
	void printHeader(const shownText& file, const headerFacts& facts, const readWords& read, bool isFull) {
		const std::string storedBytes = std::to_string(files::size(file.path));
		std::string encoding;
		std::string bytes = " bytes";
		if(file.wide) {
			encoding = ", " + file.wide->charset() + " decoded to UTF-8";
			bytes = " bytes as UTF-8 (" + std::to_string(file.wide->bytes().size()) + " in " + file.wide->charset() + ")";
		}
		if(!file.compressedAs.empty()) {
			encoding = ", " + file.compressedAs + ", shown decompressed";
			bytes = " bytes decompressed (" + storedBytes + " compressed)";
		}
		if(!file.decodedFrom.empty()) {
			encoding = ", " + legacyCharset::howRead(file.decodedFrom);
			bytes = " bytes as UTF-8 (" + storedBytes + " in " + file.decodedFrom + ")";
		}
		const std::string sentence = shownPath::of(file.path) + ": " + read.part + encoding;
		if(!isFull) {
			ftReport::verdict(sentence + briefFacts(facts) + read.levels);
			ftReport::file(file.path);
			return;
		}
		ftReport::verdict(sentence + read.levels);
		std::string full = "  line endings " + facts.whitespace.endings() + "   "
			+ std::to_string(facts.lineCount()) + " line(s)   " + std::to_string(facts.byteCount) + bytes;
		if(!facts.hasFinalNewline) full += "   no final newline";
		full += "\n";
		const std::string regions = facts.whitespace.regionsText();
		if(!regions.empty()) full += "  indent: " + regions + "\n";
		ftReport::label(full + "\n");
		ftReport::file(file.path);
	}

	[[noreturn]] void refuseBytes(const std::string& written) {
		fail("--bytes takes N (the first N), -N (the last N) or A-B (from byte A to byte B, counted from 1), not " + written);
	}

	// "N" is the first N bytes, "-N" the last N, "A-B" bytes A to B counted from 1, "0-N" the first N; the range stays
	// inside the file.
	byteRange byteRangeOf(const std::string& written, long long size) {
		if(text::isDigits(written)) return {0, std::min(size, text::toInteger(written))};
		if(text::startsWith(written, "-") && text::isDigits(std::string_view(written).substr(1))) {
			const long long length = std::min(size, text::toInteger(written.substr(1)));
			return {size - length, length};
		}
		const std::optional<regex::match> found = regex::first(BYTE_RANGE, written);
		if(!found) refuseBytes(written);
		const long long first = std::max(1LL, text::toInteger((*found)[1]));
		const long long last = text::toInteger((*found)[2]);
		if(last < first) refuseBytes(written);
		const long long offset = std::min(size, first - 1);
		return {offset, std::min(size, last) - offset};
	}

	// A byte range of the file, for content that is one long line (minified JSON, a bundle).
	void printBytes(const shownText& file, const headerFacts& facts, const flagValues& flags,
		const std::function<std::string(const byteRange&)>& bytesIn) {
		const long long size = facts.byteCount;
		const byteRange range = byteRangeOf(flags.text("--bytes"), size);
		const long long end = range.offset + range.length;
		std::string read = "bytes " + std::to_string(range.offset + 1) + "-" + std::to_string(end)
			+ " of " + std::to_string(size);
		if(end == size) read += " (end of file)";
		const std::string bytes = bytesIn(range) + "\n";
		printHeader(file, facts, {read}, flags.has("--facts"));
		ftReport::row(bytes, bytes);
	}

	// "00000010  3c 3f 70 68 70 0a 2f 2f  20 66 74 0a ...  |<?php.// ft.|", as hexdump -C prints a
	// row: the offset, the bytes in hex in two groups of eight, then the bytes again with a dot for
	// each one that is not printable ASCII.
	std::string hexRow(long long offset, std::string_view bytes) {
		std::string cells;
		std::string readable;
		for(std::size_t index = 0; index < HEX_ROW_BYTES; index++) {
			if(index == HEX_ROW_BYTES / 2) cells += ' ';
			if(index >= bytes.size()) {
				cells += "   ";
				continue;
			}
			const unsigned char byte = static_cast<unsigned char>(bytes[index]);
			cells += text::format("%02x ", byte);
			if(byte >= 0x20 && byte <= 0x7e) {
				readable += static_cast<char>(byte);
			} else {
				readable += '.';
			}
		}
		return text::format("%08llx", offset) + "  " + cells + " |" + readable + "|";
	}

	// What a cut keeps of a line, up to where a character starts, without the marker: the value a pipe step
	// reads, as cut -c1-N hands it on.
	std::string_view keptPart(const numberedLines& lines, long long number, const lineCut& cut) {
		const std::string_view line = lines.at(number);
		if(lines.lengthOf(number) <= cut.longest) return line;
		return line.substr(0, utf8Text::charStart(line, static_cast<std::size_t>(cut.width)));
	}

	void printLines(const numberedLines& lines, const lineRange& range, const lineCut& cut) {
		std::string shown;
		std::string data;
		for(long long number = range.start; number <= range.end; number++) {
			const std::string_view kept = keptPart(lines, number, cut);
			const long long lost = lines.lengthOf(number) - static_cast<long long>(kept.size());
			shown = std::to_string(number);
			// No tab here: beside a tab-indented line it was read as one level more. Measured: 40 of the 52 anchors refused
			// for their indentation held exactly one tab too many.
			shown += ':';
			shown += kept;
			// What was cut is counted, so the line cannot pass for the whole one.
			if(lost > 0) shown += "… [+" + byteSize::label(lost) + "]";
			shown += '\n';
			data = kept;
			data += '\n';
			ftReport::row(shown, data);
		}
	}

	std::size_t requiredMatch(const lineViews& lines, const std::string& pattern, const std::string& path) {
		const std::size_t index = blockResolver::findFirstMatch(lines, blockResolver::patternFromFlag(pattern));
		if(index == text::npos) fail("no line matching " + pattern + " in " + path);
		return index;
	}

	// A call names one part of the file, in one of these ways: of two, one would have been dropped without a word.
	void refuseMixedRanges(const parsedArguments& call) {
		const flagValues& flags = call.flags;
		if(flags.has("--to") && !flags.has("--from")) fail("--to needs --from, the line the span starts at");
		Strings ways;
		if(call.positional.size() > 1) ways.push_back("line numbers");
		for(const std::string way : {"--around", "--from", "--last", "--bytes"}) {
			if(flags.has(way)) ways.push_back(way);
		}
		if(ways.size() > 1) fail(text::join(" and ", ways) + " each name a part of the file: give one of them");
	}

	// One below 0 is most often meant to count from the end. 0 is taken for the first line.
	void refuseNegative(const std::string& name, long long number) {
		if(number >= 0) return;
		const std::string given = std::to_string(number);
		std::string advice;
		if(name == "start") advice = "; last=" + given.substr(1) + " reads the last " + given.substr(1) + " lines";
		fail(name + " is a line number from 1, not " + given + advice);
	}

	// The lines asked for by number, not yet held inside the file.
	lineRange numberedRange(const parsedArguments& call, long long total) {
		const flagValues& flags = call.flags;
		if(flags.has("--last")) {
			const long long last = flags.integer("--last");
			if(last < 1) fail("last is a count of lines from 1, not " + std::to_string(last));
			return {total - last + 1, total, ""};
		}
		lineRange range{1, total, ""};
		if(call.positional.size() >= 2) range.start = wholeNumber::of(call.positional[1], "start");
		if(call.positional.size() == 3) range.end = wholeNumber::of(call.positional[2], "end");
		refuseNegative("start", range.start);
		refuseNegative("end", range.end);
		return range;
	}

	// The same for any way to ask.
	lineRange rangeOf(const parsedArguments& call, const lineViews& lines, const std::string& path) {
		const flagValues& flags = call.flags;
		const long long total = static_cast<long long>(lines.size());
		if(flags.has("--around")) {
			const std::size_t index = requiredMatch(lines, flags.text("--around"), path);
			const std::string_view start = lines.front();
			const lineBlock block = containingBlocks(lines, fileFormats::of(path, start).blocks()).memberAround(index);
			return {static_cast<long long>(block.first) + 1, static_cast<long long>(block.last) + 1, block.note};
		}
		if(flags.has("--from")) {
			const std::size_t from = requiredMatch(lines, flags.text("--from"), path);
			const long long start = static_cast<long long>(from) + 1;
			if(!flags.has("--to")) return {start, total, ""};
			const std::size_t to = blockResolver::findFirstMatch(lines,
				blockResolver::patternFromFlag(flags.text("--to")), from + 1);
			if(to == text::npos) fail("no line matching " + flags.text("--to") + " after the --from line");
			return {start, static_cast<long long>(to) + 1, ""};
		}
		return numberedRange(call, total);
	}

	void holdInside(lineRange& range, long long total) {
		range.start = std::max(1LL, range.start);
		range.end = std::min(total, range.end);
		if(total > 0 && range.start > total) {
			fail("line " + std::to_string(range.start) + " is outside 1.." + std::to_string(total));
		}
		if(total > 0 && range.end < range.start) {
			fail("end " + std::to_string(range.end) + " is before start " + std::to_string(range.start));
		}
	}

	bool asksForLines(const parsedArguments& call) {
		const flagValues& flags = call.flags;
		return call.positional.size() > 1 || flags.has("--last") || flags.has("--around") || flags.has("--from");
	}

	// Where these lines stand in the text they were cut from.
	byteRange bytesOfLines(std::string_view text, const lineViews& lines, const lineRange& range) {
		if(lines.empty()) return {0, 0};
		const std::size_t next = static_cast<std::size_t>(range.end);
		const long long start = lines[static_cast<std::size_t>(range.start - 1)].data() - text.data();
		long long end = static_cast<long long>(text.size());
		if(next < lines.size()) end = lines[next].data() - text.data();
		return {start, end - start};
	}

	// The bytes, in the file as it is stored, of the lines the call asks for, which are told in its decoded text.
	byteRange storedBytesOfLines(const parsedArguments& call, const std::string& path) {
		if(!decodedFile::compressionOf(path).empty()) {
			fail("hex dumps " + shownPath::of(path) + " as it is stored, compressed, which has no lines: give bytes");
		}
		const std::string stored = files::read(path).value_or("");
		const std::string charset = encodingFacts::wideMarkOf(path);
		const std::string legacy = legacyCharset::of(stored);
		std::string text = stored;
		if(!legacy.empty()) text = legacyCharset::toUtf8(stored, legacy);
		if(!charset.empty()) text = encodingFacts::ofFile(path).toUtf8("").bytes;
		const lineViews lines = blockResolver::linesOf(text);
		lineRange range = rangeOf(call, lines, path);
		holdInside(range, static_cast<long long>(lines.size()));
		if(charset.empty()) return bytesOfLines(stored, blockResolver::linesOf(stored), range);
		const byteRange decoded = bytesOfLines(text, lines, range);
		const auto storedLength = [&](long long offset, long long length) {
			const std::string part = text::part(text, offset, length);
			return static_cast<long long>(encoding::converted(part, charset, "UTF-8").value_or("").size());
		};
		const long long afterThem = storedLength(decoded.offset + decoded.length, static_cast<long long>(text.size()));
		const long long length = storedLength(decoded.offset, decoded.length);
		return {static_cast<long long>(stored.size()) - afterThem - length, length};
	}

	// The file, or the bytes or lines asked for, as a hex dump, cut after HEX_DUMP_BYTES with a note naming the range
	// that comes next. Binary files, which every other read refuses, are what a dump is for, so the file is read
	// without fileProbe's binary check.
	int printHex(const parsedArguments& call) {
		const std::string& path = call.positional[0];
		if(!files::isFile(path)) fail(absentPaths::words({path}, "no such file"));
		long long size = files::size(path);
		// A /proc file has content and no size.
		if(size == 0) size = static_cast<long long>(files::read(path).value_or("").size());
		byteRange range{0, size};
		if(call.flags.has("--bytes")) {
			range = byteRangeOf(call.flags.text("--bytes"), size);
		} else if(asksForLines(call)) {
			range = storedBytesOfLines(call, path);
		}
		const std::size_t length = static_cast<std::size_t>(std::min(range.length, HEX_DUMP_BYTES));
		const std::optional<std::string> content = files::readPart(path, range.offset, length);
		if(!content) fail("cannot read: " + path + ": " + files::lastProblem());
		const long long last = range.offset + range.length;
		ftReport::verdict(shownPath::of(path) + ": hex of bytes " + std::to_string(range.offset + 1)
			+ "-" + std::to_string(last)
			+ " of " + std::to_string(size));
		ftReport::file(path);
		const std::size_t dumped = content->size();
		for(std::size_t at = 0; at < dumped; at += HEX_ROW_BYTES) {
			const std::string_view bytes = std::string_view(*content).substr(at, HEX_ROW_BYTES);
			const std::string row = hexRow(range.offset + static_cast<long long>(at), bytes) + "\n";
			ftReport::row(row, row);
		}
		const long long next = range.offset + static_cast<long long>(dumped);
		if(next < last) {
			ftReport::note(std::to_string(last - next) + " more bytes; bytes=\"" + std::to_string(next + 1) + "-"
				+ std::to_string(std::min(last, next + HEX_DUMP_BYTES)) + "\" dumps the next of them");
		}
		return FT_OK;
	}

	// "hidden characters: U+200B ZERO WIDTH SPACE at 2:3" for text holding characters that read
	// differently from how they look (controls, zero-width, no-break space, bidi), whatever its
	// encoding; '' when it holds none, and for a file too large to scan whole.
	std::string hiddenNote(const shownText& file) {
		if(file.wide) return file.wide->hiddenSummary();
		if(static_cast<long long>(file.content.size()) > encodingFacts::SIZE_LIMIT) return "";
		return encodingFacts::ofBytes(file.content).hiddenSummary();
	}

	// "; 5 ERROR (first line 5 at 2026-12-01T03:23:39Z, last line 37), 8 WARN, 30 INFO", counting entries (a stack
	// trace belongs to the entry above it), for a read of a log that holds at least logLevels::MIN_ENTRIES leveled
	// entries, and a note with the ERROR entries by root cause. It stands above the lines: below them it was read past,
	// and the ERROR lines were counted by eye. '' for any other read.
	std::string levelsWords(const lineViews& firstLines, const numberedLines& lines, const lineRange& range) {
		if(!logLevels::looksLikeLog(Strings(firstLines.begin(), firstLines.end()))) return "";
		levelTally tally;
		for(long long number = range.start; number <= range.end; number++) tally.add(lines.at(number), number);
		if(tally.total() < logLevels::MIN_ENTRIES) return "";
		ftReport::note(tally.causesText());
		return "; " + tally.countsWithWorstLinesText();
	}

	// "lines 10-20 of 52", with " (end of file)" when the read reached it.
	std::string linesRead(const lineRange& range, long long total) {
		if(total == 0) return "empty, 0 lines";
		std::string read = "lines " + std::to_string(range.start) + "-" + std::to_string(range.end)
			+ " of " + std::to_string(total);
		if(range.end == total) read += " (end of file)";
		return read;
	}

	// What the files beside this one add: older rotations of a log, and a config file read before with other settings.
	void writeOtherFilesNotes(const std::string& given, const flagValues& flags) {
		Strings alsoRead = pathsListed(flags.text("--listed"));
		ftReport::note(rotatedSiblings::earliestErrorWords(given, alsoRead));
		alsoRead.push_back(given);
		for(const rotatedSiblings& log : rotatedSiblings::leftOut({given}, alsoRead)) ftReport::note(log.shownWords());
		settingsDrift::writeNote(given, pathsListed(flags.text("--shown")));
	}

	std::string headerWords(const std::string& path, const headerFacts& facts, const lineRange& range) {
		std::string kind;
		if(facts.token) kind = facts.token->kind;
		return linesRead(range, facts.lineCount()) + credentialReaders::words(path, kind);
	}

	// The width asked for; without one, a preview clips every line and any other read only the very long ones.
	lineCut cutOf(const flagValues& flags, bool isPreview) {
		if(flags.has("--clip")) return lineCut::to(flags.integer("--clip"));
		if(isPreview) return lineCut::to(dataPreview::LINE_CLIP);
		return {dataPreview::LONGEST_LINE, dataPreview::LINE_CLIP};
	}

	// What was left out of the lines shown, and how to read it.
	void writeCutNote(const parsedArguments& call, const numberedLines& lines, const lineRange& range) {
		if(call.flags.has("--clip")) return;
		long long cutLines = 0;
		for(long long number = range.start; number <= range.end; number++) {
			if(lines.lengthOf(number) > dataPreview::LONGEST_LINE) cutLines++;
		}
		ftReport::note(dataPreview::cutLinesNote(cutLines));
	}

	// Of a preview the first lines alone.
	lineRange heldRange(lineRange range, long long total, bool isPreview) {
		if(isPreview) range.end = std::min(range.end, dataPreview::HEAD_LINES);
		holdInside(range, total);
		return range;
	}

	// The lines of a file that an answer shows, and how.
	struct shownLines {
		const numberedLines& lines;
		const lineRange& range;
		lineCut cut;
		// levelsWords() of them.
		std::string levels;
		bool isPreview;
	};

	void printPart(const parsedArguments& call, const shownText& file, const headerFacts& facts,
		const shownLines& part) {
		const auto& [lines, range, cut, levels, isPreview] = part;
		printHeader(file, facts, {headerWords(file.path, facts, range), levels}, call.flags.has("--facts"));
		printLines(lines, range, cut);
		ftReport::note(range.note);
		writeCutNote(call, lines, range);
		if(!isPreview) return;
		ftReport::note(dataPreview::note(file.path, facts.byteCount, range.end - range.start + 1, cut.width));
	}

	void showHeld(const parsedArguments& call, const shownText& file) {
		const flagValues& flags = call.flags;
		const headerFacts facts = headerFacts::of(file.content);
		if(flags.has("--bytes")) {
			printBytes(file, facts, flags,
				[&](const byteRange& range) { return text::part(file.content, range.offset, range.length); });
			return;
		}
		const long long total = facts.lineCount();
		const numberedLines lines{1, blockResolver::linesOf(file.content)};
		const bool isPreview = !asksForLines(call) && dataPreview::applies(file.path, facts.byteCount);
		const lineRange range = heldRange(rangeOf(call, lines.lines, file.path), total, isPreview);
		const auto sampleEnd = lines.lines.begin() + static_cast<std::ptrdiff_t>(std::min(total, LOG_SAMPLE_LINES));
		const std::string levels = levelsWords(lineViews(lines.lines.begin(), sampleEnd), lines, range);
		printPart(call, file, facts, {lines, range, cutOf(flags, isPreview), levels, isPreview});
		if(!isPreview && range.start == 1 && range.end == total) {
			ftReport::note(countByEye::note(file.path, file.content, total));
			ftReport::note(mixedTimeZones::note(file.path, file.content));
		}
		ftReport::note(hiddenNote(file));
	}

	// Of a very long line only the head is read, unless the cut keeps more of it.
	std::optional<fileSurvey::lineHeads> surveyedText(const fileSurvey& survey, const lineRange& range,
		const lineCut& cut) {
		if(cut.longest <= fileSurvey::LONGEST_WHOLE_LINE) return survey.headText(range.start, range.end);
		std::optional<std::string> text = survey.linesText(range.start, range.end);
		if(!text) return std::nullopt;
		return fileSurvey::lineHeads{std::move(*text), {}};
	}

	// A part of a large file, whose other lines are counted and not held.
	void showPart(const parsedArguments& call, const fileSurvey& survey) {
		const flagValues& flags = call.flags;
		const headerFacts& facts = survey.facts();
		shownText file;
		file.path = survey.path();
		if(flags.has("--bytes")) {
			printBytes(file, facts, flags, [&](const byteRange& range) {
				const auto bytes = files::readPart(file.path, range.offset, static_cast<std::size_t>(range.length));
				if(!bytes) fail("cannot read: " + file.path + ": " + files::lastProblem());
				return *bytes;
			});
			return;
		}
		const bool isPreview = !asksForLines(call);
		const lineRange range = heldRange(numberedRange(call, facts.lineCount()), facts.lineCount(), isPreview);
		const lineCut cut = cutOf(flags, isPreview);
		const std::optional<fileSurvey::lineHeads> read = surveyedText(survey, range, cut);
		const std::optional<fileSurvey::lineHeads> top =
			survey.headText(1, std::min(facts.lineCount(), LOG_SAMPLE_LINES));
		if(!read || !top) fail("cannot read: " + file.path + " changed while it was read");
		const numberedLines lines{range.start, blockResolver::linesOf(read->text), read->wholeLengths};
		const std::string levels = levelsWords(blockResolver::linesOf(top->text), lines, range);
		printPart(call, file, facts, {lines, range, cut, levels, isPreview});
	}
}

commands::Made commands::show() {
	return std::make_unique<showCommand>();
}

std::string showCommand::name() const {
	return "show";
}

std::string showCommand::summary() const {
	return "read a file with the facts an anchor needs (endings, whitespace)";
}

std::string showCommand::helpText() const {
	return USAGE + "\n\n"
		"Anchors instead of numbers: --around reads the enclosing block of the\n"
		"first line matching /re/; --from/--to reads the inclusive span between two\n"
		"matches. See also 'ft def <name> <file>' for a named declaration's body.\n\n"
		"Prints what you need to build a correct anchor:\n"
		"  * the line-ending style, declared rather than guessed\n"
		"  * the lines VERBATIM, so text copied from here matches byte for byte\n"
		"  * an indent: map of the file's tab/space regions and any anomaly\n\n"
		"Each line stands behind its number and a colon; the text after the colon\n"
		"is the file's own.\n\n"
		"In place of the shell: 'ft show f 10 20' is sed -n 10,20p f, --last 30 is tail -n 30,\n"
		"--bytes 500 and --bytes -500 are head -c 500 and tail -c 500, --from a --to b is\n"
		"sed -n '/a/,/b/p', --clip 300 is cut -c1-300, and --hex is xxd.\n\n"
		+ argParser::optionsHelp(spec());
}

Json showCommand::spec() const {
	return Json::object({
		{"tool", "show"},
		{"input", "file"},
		{"data", "line"},
		{"examples", Json::list({Json::object({{"args", Json::list({"{dir}/notes.txt"})}, {"expect", "result"}})})},
		{"description", "Read files (cat, head, tail, sed -n): N:text lines, verbatim"
			+ toolMentions::advice(", ready to paste as ft_batch anchors") + "; the header says"
			" when the read reached the end of the file. Several in ONE call: files=[...] "
			"or reads=[{file, start, end}, {file, around}, ...]."
			" Read only what you need: start/end, last, around=/re/ (the enclosing block), from/to=/re/ (a span)"
			+ toolMentions::advice(", ft_def for a declaration") + "."
			+ toolMentions::advice(" With the text to change in hand, call ft_batch directly.")
			+ toolMentions::advice(" A command's output: ft_pipe.")},
		{"params", Json::object({
			{"file", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"terse", true},
				{"description", "One file to read"}})},
			{"files", sharedParams::param("files", Json::object({{"cli", "mcp"}, {"path", true}}))},
			{"map", Json::object({{"type", "boolean"}, {"cli", "mcp"},
				{"description", "Only the map: endings, indentation, declarations"}})},
			{"start", Json::object({{"type", "integer"}, {"cli", "positional"}, {"terse", true},
				{"description", "First line, 1-based"}})},
			{"end", Json::object({{"type", "integer"}, {"cli", "positional"}, {"terse", true},
				{"description", "Last line (head -n)"}})},
			{"around", Json::object({{"type", "string"}, {"cli", "--around"}, {"placeholder", "re"},
				{"description", "PCRE: the block enclosing its first match"}})},
			{"from", Json::object({{"type", "string"}, {"cli", "--from"}, {"placeholder", "re"},
				{"description", "PCRE: the span starts at its first match"}})},
			{"to", Json::object({{"type", "string"}, {"cli", "--to"}, {"placeholder", "re"},
				{"description", "PCRE: the span ends at its first match after from"}})},
			{"last", Json::object({{"type", "integer"}, {"cli", "--last"}, {"placeholder", "n"}, {"terse", true},
				{"description", "The last N lines"}})},
			{"bytes", Json::object({{"type", "string"}, {"cli", "--bytes"}, {"placeholder", "range"}, {"bare", true},
				{"description", "Bytes of a one-line file: \"N\" first, \"-N\" last, \"A-B\""}})},
			{"hex", Json::object({{"type", "boolean"}, {"cli", "--hex"}, {"terse", true}, {"description", "Hex dump (xxd)"}})},
			{"clip", Json::object({{"type", "integer"}, {"cli", "--clip"}, {"placeholder", "n"},
				{"description", "Cut lines to N bytes; a cut line is no anchor"}})},
			{"reads", Json::object({{"type", "array"}, {"cli", "mcp"}, {"items", readItem()},
				{"description", "Each {file} plus start/end, around, from/to, last, bytes or map"}})},
			{"facts", Json::object({{"type", "boolean"}, {"cli", "--facts"}, {"mcp", false},
				{"description", "Print the full facts under the header: line endings, line count, bytes, indent regions"}})},
			{"listed", Json::object({{"type", "string"}, {"cli", "--listed"}, {"placeholder", "paths"}, {"mcp", false},
				{"description", "The other files of the same call, one per line: a note on rotations left out leaves them out"}})},
			{"shown", Json::object({{"type", "string"}, {"cli", "--shown"}, {"placeholder", "paths"}, {"mcp", false},
				{"description", "Files read before, one per line: a config file of the same name with other settings is noted"}})},
		})},
		{"requiredOneOf", Json::list({"file", "files", "reads"})},
		{"records", true},
	});
}

int showCommand::run(const Strings& arguments) {
	const parsedArguments call = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = call.flags;
	const std::size_t givenCount = call.positional.size();
	if(givenCount < 1 || givenCount > 3) fail(USAGE);
	refuseMixedRanges(call);
	const std::string& given = call.positional[0];
	if(flags.has("--hex")) return printHex(call);
	if(const std::optional<fileSurvey> survey = surveyOf(call)) {
		showPart(call, *survey);
	} else {
		showHeld(call, textOf(given));
	}
	if(flags.has("--bytes")) return FT_OK;
	crontabText::writeNote(given);
	writeOtherFilesNotes(given, flags);
	return FT_OK;
}
