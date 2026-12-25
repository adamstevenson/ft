#include "argParser.h"
#include "changeReporter.h"
#include "commands.h"
#include "editGuards.h"
#include "editOptions.h"
#include "encoding.h"
#include "fail.h"
#include "fileProbe.h"
#include "ftReport.h"
#include "heldFile.h"
#include "leadingMark.h"
#include "legacyCharset.h"
#include "process.h"
#include "shownPath.h"
#include "streamReader.h"
#include "streamWriter.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr std::size_t SHOWN_REMOVED_LINES = 5;

	struct lineRange {
		long long start;
		long long end;

		std::string text() const { return std::to_string(start) + ".." + std::to_string(end); }
	};

	std::string blockFromInput() {
		std::string input = console::input();
		if(input.empty()) fail("no block on stdin — pipe or heredoc the lines to insert");
		return input;
	}

	Strings linesOf(const std::string& block) {
		Strings lines = text::split("\n", block);
		if(lines.back().empty()) lines.pop_back();
		return lines;
	}

	// '' for UTF-8, and for a block that is the same in any charset.
	std::string charsetFor(const std::string& path, const std::string& block) {
		if(!legacyCharset::changes(block)) return "";
		return legacyCharset::ofFile(path);
	}

	// Each line takes the ending of the line it replaces, one past them that of the last.
	void writeBlock(streamWriter& writer, const Strings& block, const Strings& endings) {
		const std::size_t last = endings.size() - 1;
		std::size_t index = 0;
		for(std::string_view line : block) {
			const std::string& ending = endings[std::min(index, last)];
			if(ending == "\r\n" && line.ends_with('\r')) line.remove_suffix(1);
			writer.writeLine(line, ending);
			index++;
		}
	}

	// Copies the file to the writer with the block in the range's place.
	void replaceRange(const fileProbe& probe, streamWriter& writer, changeReporter& reporter,
		const lineRange& range, const Strings& block) {
		streamReader reader = streamReader::ofFile(probe.path());
		Strings removed;
		Strings endings;
		while(const std::optional<streamReader::line> line = reader.nextLine()) {
			const long long number = reader.lineCount();
			if(number < range.start || number > range.end) {
				writer.writeLine(line->content, line->terminator);
				continue;
			}
			if(removed.size() < SHOWN_REMOVED_LINES) removed.emplace_back(line->content);
			endings.emplace_back(line->terminator);
			const bool losesMark = number == 1
				&& leadingMark::lengthIn(line->content) > leadingMark::lengthIn(block[0]);
			if(losesMark) writer.writeRaw(encoding::BYTE_ORDER_MARK);
			if(number == range.end) writeBlock(writer, block, endings);
		}
		if(range.end > reader.lineCount()) {
			fail("line range " + range.text() + " is outside 1.." + std::to_string(reader.lineCount()));
		}
		reporter.recordChange(range.start, text::join("\n", removed), text::join("\n", block));
		writer.finish(reader.hadTrailingTerminator());
	}

	class setlinesCommand : public ftCommand {
	public:
		std::string name() const override { return "setlines"; }
		std::string summary() const override { return "replace a line range with a block from stdin"; }
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::setlines() {
	return std::make_unique<setlinesCommand>();
}

std::string setlinesCommand::helpText() const {
	return "usage: ft setlines <file> <start> <end>\n\n"
		"ALL flags come before the file.\n\n"
		"Replaces lines <start>..<end> inclusive (1-based) with the block\n"
		"read from standard input.\n\n"
		+ argParser::optionsHelp(spec());
}

Json setlinesCommand::spec() const {
	return Json::object({
		{"tool", nullptr},
		{"records", true},
		{"description", "Replace a line range with a block from stdin (CLI only; "
			"the MCP face edits by anchor through ft_batch)."},
		{"params", Json::object({
			{"file", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"required", true},
				{"description", "File to edit"}})},
			{"start", Json::object({{"type", "integer"}, {"cli", "positional"}, {"required", true},
				{"description", "First line to replace, 1-based"}})},
			{"end", Json::object({{"type", "integer"}, {"cli", "positional"}, {"required", true},
				{"description", "Last line to replace, inclusive"}})},
			{"dry", editOptions::flag("--dry", "Report, write nothing")},
			{"allow_invalid", editOptions::allowInvalid()},
			{"diff", editOptions::diff()},
		})},
	});
}

int setlinesCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const Strings& positional = parsed.positional;
	if(positional.size() != 3) fail("usage: ft setlines <file> <start> <end>");
	const lineRange range{wholeNumber::of(positional[1], "<start>"), wholeNumber::of(positional[2], "<end>")};
	if(range.start < 1 || range.end < range.start) fail("line range " + range.text() + " is invalid");
	std::string given = blockFromInput();
	editGuards::requireWritable(positional[0]);
	const bool isDry = parsed.flags.has("--dry");
	std::optional<heldFile> held;
	if(!isDry) held.emplace(fileProbe::probe(positional[0]).path());
	// Another edit may have been waited for, so the file is looked at only now.
	const fileProbe probe = fileProbe::probe(positional[0]);
	const std::string& path = probe.path();
	const std::string charset = charsetFor(path, given);
	if(!charset.empty()) given = legacyCharset::fromUtf8(given, charset, path);
	const Strings block = linesOf(given);
	streamWriter writer(path, probe.terminator());
	changeReporter reporter(parsed.flags.has("--diff"));
	replaceRange(probe, writer, reporter, range, block);
	writer.settle();
	reporter.compare(path, probe.size(), writer);

	const std::string summary = path + ": replaced lines " + range.text()
		+ " with " + std::to_string(block.size()) + " line(s)";
	std::string replacing;
	if(isDry) {
		ftReport::verdict("ft: dry run — " + summary + ", nothing written");
	} else {
		editGuards::requireResultParses(path, writer.settle(), parsed.flags);
		held->requireUnchanged();
		replacing = writer.commit();
		ftReport::verdict(summary + ftReport::DONE);
	}
	ftReport::row("", shownPath::onOneLine(path) + "\n");
	reporter.show();
	if(!charset.empty()) ftReport::note(legacyCharset::keptNote(charset));
	if(isDry) return FT_OK;
	ftReport::file(path);
	if(!replacing.empty()) ftReport::note(replacing);
	return FT_OK;
}
