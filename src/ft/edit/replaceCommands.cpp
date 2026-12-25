#include "argParser.h"
#include "commands.h"
#include "editOptions.h"
#include "fail.h"
#include "ftSchema.h"
#include "streamReplaceEngine.h"

namespace {
	Json numberOption(const std::string& flag, const std::string& description) {
		return Json::object({{"type", "integer"}, {"cli", flag}, {"placeholder", "n"}, {"description", description}});
	}

	Json textArgument(const std::string& description) {
		return Json::object({{"type", "string"}, {"cli", "positional"}, {"required", true}, {"description", description}});
	}

	Json filesArgument() {
		return Json::object({{"type", "array"}, {"cli", "positional"}, {"path", true}, {"required", true}, {"terse", true},
			{"description", "Files to edit"}});
	}

	// The options both commands take, so they and the one ft_replace tool read the same text.
	Json commonOptions() {
		return Json::object({
			{"expect", numberOption("--expect", "Write nothing unless exactly N replacements")},
			{"first", Json::object({{"type", "boolean"}, {"cli", "--first"}, {"terse", true},
				{"description", "Only the first match per file"}})},
			{"dry", editOptions::flag("--dry", "Report, write nothing")},
			{"allow_invalid", editOptions::allowInvalid()},
			{"expand", editOptions::flag("--expand", "Fill {file} {basename} {stem} {ext} {dir} in the replacement")},
			{"diff", editOptions::diff()},
			{"stdin", Json::object({{"type", "boolean"}, {"cli", "--stdin"}, {"hidden", true},
				{"description", "Retired: refused with a pointer to ft batch"}})},
		});
	}

	Json regexOptions() {
		return Json::object({
			{"ignore_case", editOptions::flag("-i", "Case-insensitive")},
			{"multiline", editOptions::flag("-m", "^ and $ match at line breaks")},
			{"dotall", editOptions::flag("-s", ". matches newlines too")},
			{"window", numberOption("--window", "Let a match span up to N lines")},
		});
	}

	// The regex options as ft_replace has them: they mean something only with regex=true, and are no part of ft
	// replace's own command line.
	Json regexOptionsOfTool() {
		Json options = regexOptions();
		for(auto& [name, option] : options.fields()) {
			option["when"] = "regex";
			option["description"] = "regex: " + option["description"].text();
		}
		return options;
	}

	struct replaceArguments {
		std::string search;
		std::string replacement;
		Strings paths;
	};

	replaceArguments argumentsOf(const parsedArguments& parsed, const std::string& usage) {
		if(parsed.flags.has("--stdin")) {
			fail("--stdin is retired — use ft batch instead:\n"
				"  ft batch <file...> <<'EOF'\n  <boundary> replace\n  <anchor>\n"
				"  <boundary> with\n  <replacement>\n  EOF\n"
				"  batch takes several files too, and can delete/insert in the same call");
		}
		const Strings& given = parsed.positional;
		if(given.size() < 3) fail(usage);
		return {given[0], given[1], Strings(given.begin() + 2, given.end())};
	}

	class replaceCommand : public ftCommand {
	public:
		std::string name() const override { return "replace"; }
		std::string summary() const override { return "literal search & replace across one or more files"; }
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	class rereplaceCommand : public ftCommand {
	public:
		std::string name() const override { return "rereplace"; }
		std::string summary() const override { return "regex search & replace (PCRE, $1 backrefs) across files"; }
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::replace() {
	return std::make_unique<replaceCommand>();
}

commands::Made commands::rereplace() {
	return std::make_unique<rereplaceCommand>();
}

std::string replaceCommand::helpText() const {
	return "usage: ft replace [flags] <search> <replacement> <file...>\n"
		"ALL flags come before the search text and the files.\n\n"
		"Replaces every literal occurrence of <search> with <replacement>.\n"
		"The search text may span lines. For several edits in one atomic\n"
		"pass, or for delete/insert, use ft batch.\n\n"
		+ argParser::optionsHelp(spec());
}

Json replaceCommand::spec() const {
	Json params = Json::object({
		{"search", textArgument("Text to find (a PCRE with regex)")},
		{"replacement", textArgument("Replacement ($1 with regex)")},
		{"files", filesArgument()},
		{"regex", Json::object({{"type", "boolean"}, {"cli", "command"}, {"command", "rereplace"}, {"terse", true},
			{"description", "search is a PCRE"}})},
	});
	sharedParams::addFields(params, regexOptionsOfTool());
	sharedParams::addFields(params, commonOptions());
	return Json::object({
		{"tool", "replace"},
		{"records", true},
		{"input", nullptr},
		{"data", "path, replacements"},
		{"examples", Json::list({Json::object({{"args", Json::list({"alpha", "omega", "{dir}/notes.txt"})},
			{"expect", "result"}})})},
		{"description", "Bulk find/replace across files: literal by default, regex=true for PCRE with $1 backrefs."},
		{"params", params},
	});
}

int replaceCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const replaceArguments given = argumentsOf(parsed, "usage: ft replace <search> <replacement> <file...>");
	literalReplacer replacer(given.search, given.replacement);
	streamReplaceEngine::run(given.paths, parsed.flags, replacer);
	return FT_OK;
}

std::string rereplaceCommand::helpText() const {
	return "usage: ft rereplace [-i] [-m] [-s] [--window <n>] <pattern> <replacement> <file...>\n\n"
		"PCRE replace; give <pattern> without delimiters, use $1..$9 in the\n"
		"replacement for capture groups. Matching streams line by line: a\n"
		"pattern that spans lines needs --window (its maximum line span), with\n"
		"which ^ and $ still match at each line break, as with -m.\n\n"
		+ argParser::optionsHelp(spec());
}

Json rereplaceCommand::spec() const {
	Json params = Json::object({
		{"pattern", textArgument("PCRE pattern, without delimiters")},
		{"replacement", textArgument("Replacement text; $1..$9 for capture groups")},
		{"files", filesArgument()},
	});
	sharedParams::addFields(params, regexOptions());
	sharedParams::addFields(params, commonOptions());
	return Json::object({
		{"tool", nullptr},
		{"records", true},
		{"description", "PCRE search & replace across files; the MCP face reaches it as ft_replace with regex=true."},
		{"params", params},
	});
}

int rereplaceCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const replaceArguments given = argumentsOf(parsed,
		"usage: ft rereplace [-i] [-m] [-s] [--window <n>] <pattern> <replacement> <file...>");
	std::string modifiers;
	for(const char modifier : {'i', 'm', 's'}) {
		if(parsed.flags.has(std::string("-") + modifier)) modifiers += modifier;
	}
	const long long window = parsed.flags.integer("--window", 1);
	if(window < 1) fail("--window needs a line count of 1 or more");
	std::size_t windowLines = static_cast<std::size_t>(window);
	if(parsed.flags.has("-s") && !parsed.flags.has("--window")) windowLines = textReplacer::WHOLE_FILE;
	// ^ and $ stand at the ends of a line, as in a search line by line, not of the window.
	if(windowLines > 1) modifiers += 'm';
	regexReplacer replacer(given.search, modifiers, given.replacement, windowLines);
	streamReplaceEngine::run(given.paths, parsed.flags, replacer);
	return FT_OK;
}
