#include "argParser.h"
#include "blockResolver.h"
#include "commands.h"
#include "fail.h"
#include "fileFormats.h"
#include "ftReport.h"
#include "shownPath.h"
#include "sourceText.h"
#include "undeclaringLines.h"

namespace {
	class defCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	// The lines that seem to declare a name, in order: those in code, and those in a comment or a text.
	struct declaringLines {
		std::vector<std::size_t> live;
		std::vector<std::size_t> quoted;
	};

	declaringLines declaringLinesOf(const std::string& name, const lineViews& lines, const fileFormat& format) {
		declaringLines found;
		undeclaringLines undeclaring(format);
		std::size_t passed = 0;
		for(const std::size_t index : blockResolver::allMatches(lines, format.declarationOf(name))) {
			for(; passed < index; passed++) undeclaring.holds(lines[passed]);
			passed++;
			if(undeclaring.holds(lines[index])) {
				found.quoted.push_back(index);
			} else {
				found.live.push_back(index);
			}
		}
		return found;
	}

	// "L12, L40", from one of them on.
	std::string placesFrom(const std::vector<std::size_t>& indexes, std::size_t first) {
		Strings places;
		const std::size_t count = indexes.size();
		for(std::size_t place = first; place < count; place++) places.push_back("L" + std::to_string(indexes[place] + 1));
		return text::join(", ", places);
	}
}

commands::Made commands::def() {
	return std::make_unique<defCommand>();
}

std::string defCommand::name() const {
	return "def";
}

std::string defCommand::summary() const {
	return "read the whole body of a named declaration (locate + slice in one call)";
}

std::string defCommand::helpText() const {
	return "usage: ft def <name> <file>\n\n"
		"Finds where <name> is DECLARED (function, class, method, const — by\n"
		"language) and prints its whole body: the brace-balanced block for C-like\n"
		"files, the indented block for Python/YAML, the section, element, table or\n"
		"target of that name in a settings, HTML, SQL or make file. Replaces the\n"
		"grep-then-sed two-step. Several declarations: the first is shown, the\n"
		"rest noted with their line numbers.\n";
}

Json defCommand::spec() const {
	return Json::object({
		{"tool", "def"},
		{"input", "file"},
		{"data", "line"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"total", "{dir}/code.php"})}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"missing", "{dir}/code.php"})}, {"expect", "noResult"}}),
		})},
		{"description", "Read the whole body of a NAMED declaration (function, class, method, const) in one call, "
			"found where it is"
			" declared, not called; other declarations of the name are listed with their lines."},
		{"params", Json::object({
			{"name", Json::object({{"type", "string"}, {"cli", "positional"}, {"required", true},
				{"description", "The declared name"}})},
			{"file", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"required", true},
				{"terse", true},
				{"description", "File to read"}})},
		})},
		{"records", true},
	});
}

int defCommand::run(const Strings& arguments) {
	const Strings positional = argParser::parseSpec(spec(), arguments).positional;
	if(positional.size() != 2) fail("usage: ft def <name> <file>");
	const std::string& name = positional[0];
	const sourceText source = sourceText::of(positional[1]);
	const std::string& path = source.path;
	const lineViews lines = blockResolver::linesOf(source.content);
	const fileFormat& format = fileFormats::of(path, source.content);
	auto [declared, quoted] = declaringLinesOf(name, lines, format);
	// What stands in a comment or a text is shown where nothing else is found.
	const bool isQuoted = declared.empty();
	if(isQuoted) declared.swap(quoted);
	const std::string shown = shownPath::of(path);
	if(declared.empty()) return ftReport::noResult("no declaration of '" + name + "' in " + shown);
	const lineBlock body = format.blocks().openedAt(lines, declared[0]);
	ftReport::verdict(shown + ": " + name + ", " + std::to_string(body.last - body.first + 1) + " line(s), L"
		+ std::to_string(body.first + 1) + "-" + std::to_string(body.last + 1) + source.readingWords());
	ftReport::label("\n");
	ftReport::file(path);
	for(std::size_t index = body.first; index <= body.last; index++) {
		const std::string line = std::string(lines[index]) + "\n";
		ftReport::row(std::to_string(index + 1) + ":" + line, line);
	}
	if(!body.note.empty()) ftReport::note(body.note);
	if(isQuoted) ftReport::note("it stands in a comment or a text, and no other declaration of '" + name + "' was found");
	if(!quoted.empty()) ftReport::note("in a comment or a text also at " + placesFrom(quoted, 0));
	if(declared.size() == 1) return FT_OK;
	ftReport::note(std::to_string(declared.size()) + " declarations of '" + name + "'; showed the first, also at "
		+ placesFrom(declared, 1));
	return FT_OK;
}
