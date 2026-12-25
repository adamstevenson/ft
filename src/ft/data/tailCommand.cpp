#include "argParser.h"
#include "atomicFile.h"
#include "commands.h"
#include "crontabText.h"
#include "decodedFile.h"
#include "fail.h"
#include "fileProbe.h"
#include "files.h"
#include "ftReport.h"
#include "hash.h"
#include "logReader.h"
#include "patternLimit.h"
#include "regexTools.h"
#include "shownPath.h"
#include "stateFolder.h"
#include "wallClock.h"
#include "wording.h"

namespace {
	const std::string USAGE = "usage: ft tail [--lines <n>] [--cursor <name>] [--pattern <re>] <file>";
	constexpr long long DEFAULT_LINES = 50;
	constexpr long long MAX_LINES = 5000;
	// A later read shows at most this many of the new lines, the newest.
	constexpr long long NEW_LINES_SHOWN = 500;
	constexpr std::size_t CLIP = 300;

	// Where a caller last stopped reading a log: one small JSON file per log path and cursor name in the XDG state
	// folder, so each caller sees each line once.
	class tailCursor {
	public:
		struct place {
			long long inode;
			long long offset;
			// When it was read.
			long long read;
			// A digest of the bytes just before the offset, '' in a cursor an older ft wrote.
			std::string end;
		};

		tailCursor(const std::string& path, const std::string& name)
			: path(path), name(name), folder(stateFolder::of("tail")),
				file(folder + "/" + hash::ofText(path + "\n" + name, "sha1") + ".json") {}

		// Nothing before the first read.
		std::optional<place> previous() const {
			const Json::Parsed saved = Json::parse(files::read(file).value_or(""));
			const Json& state = saved.value;
			if(state["inode"].isNull() || state["offset"].isNull() || state["read"].isNull()) return std::nullopt;
			return place{state["inode"].integer(), state["offset"].integer(), state["read"].integer(),
				state["end"].text()};
		}

		static std::string digestOf(const std::string& bytes) {
			return hash::ofText(bytes, "sha1");
		}

		void save(logReader& reader) const {
			if(!files::isFolder(folder) && !files::makeFolder(folder, 0700, true)) {
				fail("cannot keep a tail cursor in " + folder + ": " + files::lastProblem());
			}
			const Json state = Json::object({{"path", path}, {"cursor", name}, {"inode", reader.inode()},
				{"offset", reader.end()}, {"read", wallClock::now()},
				{"end", digestOf(reader.endBefore(reader.end()))}});
			Json::Style style;
			style.bareSlashes = true;
			atomicFile::write(file, state.encoded(style).value_or("") + "\n", 0600);
		}

	private:
		std::string path;
		std::string name;
		std::string folder;
		std::string file;
	};

	std::string firstReadText(const std::string& shown, const logReader::scan& scan, long long size, bool hasPattern) {
		std::string lines = quantity::of(scan.lines.size(), "line", "lines");
		if(hasPattern) lines += " matching pattern";
		if(scan.onlyLastBytes > 0) lines += " in its last " + byteSize::label(scan.onlyLastBytes) + ", no more were searched";
		return shown + ": first read, the last " + lines + " (of " + byteSize::exactWithin(size) + "); "
			"later calls show only new lines";
	}

	std::string laterReadText(const std::string& shown, const logReader::scan& scan, long long lastRead, bool hasPattern) {
		const std::string since = " since the last read " + duration::age(wallClock::now() - lastRead) + " ago";
		if(scan.total == 0) return shown + ": no new lines" + since;
		std::string text = shown + ": " + quantity::of(scan.total, "new line", "new lines") + since;
		if(hasPattern) text += ", " + std::to_string(scan.matched) + " matching pattern";
		const long long shownCount = static_cast<long long>(scan.lines.size());
		if(scan.matched > shownCount) text += "; showing the newest " + std::to_string(shownCount);
		return text;
	}

	// Why the file is not the one the cursor last saw, and so is read from its start; '' when it is.
	std::string restartNote(const std::string& shown, const tailCursor::place& previous, logReader& reader) {
		if(previous.inode != reader.inode()) {
			return shown + " was replaced since the last read (a new file, as after log rotation); read from the start";
		}
		if(reader.size() < previous.offset) {
			return shown + " shrank from " + byteSize::exact(previous.offset) + " to " + byteSize::exact(reader.size())
				+ " since the last read (truncated); read from the start";
		}
		if(!previous.end.empty() && tailCursor::digestOf(reader.endBefore(previous.offset)) != previous.end) {
			return shown + " was cut and written again since the last read; read from the start";
		}
		return "";
	}

	void emitLines(const Strings& lines, const std::string& path) {
		for(const std::string& line : lines) ftReport::row(utf8Text::clipped(line, CLIP) + "\n", line + "\n");
		if(!lines.empty()) ftReport::file(path);
	}

	// The count of entries by level, then the last entry at each level, so the newest ERROR is named without a search,
	// and the ERROR entries by root cause.
	void emitLevels(levelTally& tally) {
		if(tally.total() == 0) return;
		ftReport::label("levels: " + tally.countsText() + "\n");
		for(const std::string& text : tally.lastLineTexts()) ftReport::label(utf8Text::clipped(text, CLIP) + "\n");
		const std::string causes = tally.causesText();
		if(!causes.empty()) ftReport::note(causes);
	}

	class tailCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::tail() {
	return std::make_unique<tailCommand>();
}

std::string tailCommand::name() const {
	return "tail";
}

std::string tailCommand::summary() const {
	return "new lines of a log since the last read, with a count by level";
}

std::string tailCommand::helpText() const {
	return USAGE + "\n\n"
		"The first read shows the last --lines lines (default 50); each later read shows only the\n"
		"lines added since, from a cursor per file and --cursor name kept in\n"
		"$XDG_STATE_HOME/ft/tail (default ~/.local/state/ft/tail). A file that shrank, was replaced\n"
		"or was written again is said, then read from the start. An unfinished last line waits for the\n"
		"next read. Ends with a count by level (ERROR, WARN, INFO, PHP Fatal, PHP Warning, PHP Notice),\n"
		"read from each line's level field, and the last line at each level with its line number. Exit 2\n"
		"when there is no new line.\n\n"
		+ argParser::optionsHelp(spec());
}

Json tailCommand::spec() const {
	return Json::object({
		{"tool", "tail"},
		{"input", "file"},
		{"data", "line"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"{dir}/app.log"})}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"--pattern", "PANIC", "{dir}/app.log"})}, {"expect", "noResult"}}),
		})},
		{"description", "New lines of a log since YOUR last read (tail -f): the first call shows the last lines, "
			"each later call only what was added; rotation is noticed. Ends with counts by level. "
			"Exit 2 when nothing is new."},
		{"params", Json::object({
			{"file", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"required", true},
				{"terse", true},
				{"description", "The log file"}})},
			{"lines", Json::object({{"type", "integer"}, {"cli", "--lines"}, {"placeholder", "n"},
				{"description", "First read: the last N lines (default 50)"}})},
			{"cursor", Json::object({{"type", "string"}, {"cli", "--cursor"}, {"placeholder", "name"},
				{"description", "Name for a separate read position"}})},
			{"pattern", Json::object({{"type", "string"}, {"cli", "--pattern"}, {"placeholder", "re"}, {"terse", true},
				{"description", "Only lines matching this PCRE"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int tailCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = parsed.flags;
	if(parsed.positional.size() != 1) fail(USAGE);
	const std::string& path = parsed.positional[0];
	if(!files::isFile(path)) fileProbe::ofDecodedText(path);
	long long keep = DEFAULT_LINES;
	if(flags.has("--lines")) keep = positiveNumber::from(flags.text("--lines"), "--lines", MAX_LINES);
	std::string pattern;
	if(flags.has("--pattern")) pattern = regexTools::delimit(flags.text("--pattern"));
	const tailCursor cursor(files::resolved(path).value_or(""), flags.text("--cursor"));
	logReader reader(path, pattern);
	const std::optional<tailCursor::place> previous = cursor.previous();
	std::string shown = shownPath::of(path);
	const std::string howRead = decodedFile::howRead(path);
	if(!howRead.empty()) shown += " (" + howRead + ")";
	std::string note;
	std::string sentence;
	logReader::scan scan;
	if(!previous) {
		scan = reader.lastLines(keep);
		sentence = firstReadText(shown, scan, reader.size(), !pattern.empty());
	} else {
		note = restartNote(shown, *previous, reader);
		long long start = 0;
		if(note.empty()) start = previous->offset;
		scan = reader.linesFrom(start, NEW_LINES_SHOWN);
		sentence = laterReadText(shown, scan, previous->read, !pattern.empty());
	}
	cursor.save(reader);
	if(scan.matched == 0) {
		if(!note.empty()) sentence += "; " + note;
		sentence += patternLimit::clause(scan.unchecked, "line", "lines");
		return ftReport::noResult(sentence);
	}
	ftReport::verdict(sentence);
	if(!note.empty()) ftReport::note(note);
	if(scan.unchecked > 0) ftReport::note(patternLimit::words(scan.unchecked, "line", "lines"));
	emitLines(scan.lines, path);
	emitLevels(scan.tally);
	crontabText::writeNote(path);
	return FT_OK;
}
