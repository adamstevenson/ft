#include "argParser.h"
#include "blockResolver.h"
#include "commands.h"
#include "declarationScan.h"
#include "fail.h"
#include "fileFormats.h"
#include "ftReport.h"
#include "shownPath.h"
#include "sourceText.h"
#include "wording.h"

namespace {
	class outlineCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	// "  (lines 26-33)": where a declaration ends, so the gap to the next one, which may hold top-level code, is never
	// read as its length. '' for one that is a single line, and in a format with no block syntax.
	std::string spanWords(const lineBlock& body) {
		if(body.last <= body.first) return "";
		return "  (lines " + std::to_string(body.first + 1) + "-" + std::to_string(body.last + 1) + ")";
	}

	// spanWords() of each declaration, in order.
	Strings spansOf(const declarationScan& scan, const std::string& content, const blockStyle& blocks) {
		if(!blocks.isKnown()) return Strings(scan.declarations().size());
		std::vector<std::size_t> starts;
		for(const auto& [number, declaration] : scan.declarations()) {
			starts.push_back(static_cast<std::size_t>(number - 1));
		}
		Strings spans;
		for(const lineBlock& body : blocks.openedAtEach(blockResolver::linesOf(content), starts)) {
			spans.push_back(spanWords(body));
		}
		return spans;
	}
}

commands::Made commands::outline() {
	return std::make_unique<outlineCommand>();
}

std::string outlineCommand::name() const {
	return "outline";
}

std::string outlineCommand::summary() const {
	return "map a file's declarations to line numbers (structure without the body)";
}

std::string outlineCommand::helpText() const {
	return "usage: ft outline <file>\n\n"
		"Prints the file's declaration lines (classes, functions, methods,\n"
		"consts, markdown headings; the sections of a settings file, the\n"
		"tables of an SQL file) with their line numbers. Pair it with\n"
		"'replace L10-20' or 'delete L10-20' of ft batch to edit by number\n"
		"without quoting anchors at all.\n";
}

Json outlineCommand::spec() const {
	return Json::object({
		{"tool", "outline"},
		{"input", "file"},
		{"data", "line number, declaration"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"{dir}/code.php"})}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"{dir}/notes.txt"})}, {"expect", "noResult"}}),
		})},
		{"description", "Map a file: declaration lines with numbers."},
		{"params", Json::object({
			{"file", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"required", true},
				{"terse", true},
				{"description", "File to map"}})},
		})},
		{"records", true},
	});
}

int outlineCommand::run(const Strings& arguments) {
	const Strings paths = argParser::parseSpec(spec(), arguments).positional;
	if(paths.size() != 1) fail("usage: ft outline <file>");
	const std::string& path = paths[0];
	const sourceText source = sourceText::of(path);
	const fileFormat& format = fileFormats::of(path, source.content);
	const declarationScan scan = declarationScan::of(*byteStream::ofText(source.content), format);
	const std::string shown = shownPath::of(path);
	const std::string lineCount = quantity::of(scan.lineCount(), "line", "lines") + source.readingWords();
	if(scan.declarations().empty()) return ftReport::noResult(shown + ": no declarations recognized in " + lineCount);
	const std::string found = quantity::of(scan.declarations().size(),
		"declaration", "declarations");
	ftReport::verdict(shown + ": " + found + " in " + lineCount);
	ftReport::file(path);
	const Strings spans = spansOf(scan, source.content, format.blocks());
	auto span = spans.begin();
	for(const auto& [number, declaration] : scan.declarations()) {
		const std::string header = utf8Text::clipped(declaration, declarationScan::SHOWN_WIDTH);
		const std::string data = std::to_string(number) + "\t" + text::trim(header) + "\n";
		ftReport::row(text::format("%5lld: ", number) + header + *span + "\n", data);
		++span;
	}
	return FT_OK;
}
