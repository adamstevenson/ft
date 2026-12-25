#include "argParser.h"

#include "copiedQuotes.h"
#include "fail.h"
#include "ftReport.h"
#include "wording.h"

namespace {
	constexpr std::size_t DESCRIPTION_WIDTH = 56;
	constexpr std::size_t LABEL_WIDTH = 20;

	// The spec's flags split into boolean and value-taking spellings, each mapped to its canonical form.
	struct flagTable {
		Strings booleans = {argParser::IGNORED_FLAG};
		Strings valued;
		orderedMap<std::string, std::string> canonical;
		// The canonical spelling of those whose value is a list, a,b.
		Strings lists;

		Strings all() const {
			Strings spellings = booleans;
			spellings.insert(spellings.end(), valued.begin(), valued.end());
			return spellings;
		}
	};

	bool isFlag(const std::string& cli) {
		return text::startsWith(cli, "-");
	}

	// A stdin or positional param with a 'flag' is switched on by that flag (ps --holding <path...>): the CLI
	// reads from the flag the mode the MCP face sets by giving the param.
	bool takesModeFlag(const Json& definition) {
		const std::string cli = definition["cli"].text();
		return (cli == "stdin" || cli == "positional") && definition.has("flag");
	}

	std::string placeholderOf(const Json& definition) {
		if(definition.has("placeholder")) return definition["placeholder"].text();
		return "value";
	}

	// "--holding <path...>": a positional mode flag names the arguments it takes.
	std::string modeFlagLabel(const Json& definition) {
		const std::string flag = definition["flag"].text();
		if(definition["cli"].text() != "positional") return flag;
		return flag + " <" + placeholderOf(definition) + "...>";
	}

	bool takesList(const Json& definition) {
		return text::isOneOf(definition["placeholder"].text(), {"glob", "globs", "list"});
	}

	flagTable tableOf(const Json& spec) {
		flagTable table;
		for(const auto& [name, definition] : spec["params"].fields()) {
			const std::string cli = definition["cli"].text();
			if(takesModeFlag(definition)) {
				table.booleans.push_back(definition["flag"].text());
				continue;
			}
			if(!isFlag(cli) || definition.has("when")) continue;
			Strings spellings = definition["aliases"].texts();
			spellings.insert(spellings.begin(), cli);
			const bool isBoolean = definition["type"].text() == "boolean";
			if(takesList(definition)) table.lists.push_back(cli);
			for(const std::string& spelling : spellings) {
				table.canonical[spelling] = cli;
				if(isBoolean) {
					table.booleans.push_back(spelling);
				} else {
					table.valued.push_back(spelling);
				}
			}
		}
		return table;
	}

	// A known flag after the content is almost always the old trailing-flag habit, not literal text. Say so
	// instead of taking it as data and failing later with a confusing miss.
	void rejectLateFlags(const Strings& positional, const Strings& known) {
		for(std::size_t offset = 1; offset < positional.size(); offset++) {
			const std::string& token = positional[offset];
			if(!text::isOneOf(token, known)) continue;
			fail("'" + token + "' is a flag but appears after the content — all flags go FIRST:"
				+ " ft <command> [flags] <file/content>.\n  if '" + token + "' really is literal text, put -- before the content");
		}
	}

	// Only one of two values would count, and which one was meant is for the caller to say.
	void refuseSecondValue(const std::string& flag, const std::string& first, const std::string& second, bool isList) {
		if(first == second) return;
		if(isList) fail(flag + " is given twice; give one list: " + flag + " '" + first + "," + second + "'");
		fail(flag + " is given twice, as '" + first + "' and as '" + second + "'");
	}

	parsedArguments parse(const Strings& arguments, const flagTable& table) {
		parsedArguments parsed;
		flagValues known;
		std::size_t index = 0;
		bool isMarkedContent = false;
		while(index < arguments.size()) {
			const std::string& argument = arguments[index];
			if(argument == "--") {
				isMarkedContent = true;
				index++;
				break;
			}
			if(text::isOneOf(argument, table.booleans)) {
				parsed.flags.set(argument);
				index++;
				continue;
			}
			if(!text::isOneOf(argument, table.valued)) break;
			if(index + 1 >= arguments.size()) fail("option " + argument + " needs a value");
			const std::string flag = table.canonical.get(argument);
			const std::string& value = arguments[index + 1];
			refuseSecondValue(flag, known.text(flag, value), value, text::isOneOf(flag, table.lists));
			known.set(flag, value);
			parsed.flags.set(argument, value);
			index += 2;
		}
		parsed.positional.assign(arguments.begin() + static_cast<std::ptrdiff_t>(index), arguments.end());
		if(!isMarkedContent) rejectLateFlags(parsed.positional, table.all());
		return parsed;
	}

	// The flag values with copied quotes dropped where a value takes none, each drop said in a reading, so a
	// tool reads size='"+4096"' on the CLI as the MCP face reads it. Only a tool answers through ftReport.
	void dropCopiedQuotes(const Json& spec, flagValues& flags) {
		const Json& params = spec["params"];
		Json byName = Json::object();
		for(const auto& [name, definition] : params.fields()) {
			const std::string cli = definition["cli"].text();
			const bool isValued = isFlag(cli) && definition["type"].text() != "boolean";
			if(isValued && !definition.has("when") && flags.has(cli)) byName[name] = flags.text(cli);
		}
		const copiedQuotes::reading read = copiedQuotes::unquoted(params, byName);
		for(const auto& [name, value] : read.values.fields()) flags.set(params[name]["cli"].text(), value.text());
		for(const std::string& note : read.notes) ftReport::reading(note);
	}

	std::string optionRow(const std::string& label, const std::string& description) {
		const Strings lines = text::split("\n", text::wrap(description, DESCRIPTION_WIDTH));
		std::string row = "  " + text::padRight(label, LABEL_WIDTH) + " " + lines[0] + "\n";
		for(std::size_t line = 1; line < lines.size(); line++) row += std::string(LABEL_WIDTH + 3, ' ') + lines[line] + "\n";
		return row;
	}

	std::string flagLabel(const Json& definition) {
		std::string label = definition["cli"].text();
		if(definition.has("aliases")) label += ", " + text::join(", ", definition["aliases"].texts());
		if(definition["type"].text() == "boolean") return label;
		return label + " <" + placeholderOf(definition) + ">";
	}
}

flagValues flagValues::only(const Strings& flags) const {
	flagValues chosen;
	for(const auto& [flag, value] : values) {
		if(text::isOneOf(flag, flags)) chosen.set(flag, value);
	}
	return chosen;
}

long long flagValues::integer(const std::string& flag, long long fallback) const {
	const std::string* value = values.find(flag);
	if(value == nullptr) return fallback;
	return wholeNumber::of(*value, flag);
}

parsedArguments argParser::parseSpec(const Json& spec, const Strings& arguments) {
	const flagTable table = tableOf(spec);
	parsedArguments parsed = parse(arguments, table);
	const orderedMap<std::string, std::string> given = parsed.flags.all();
	for(const auto& [flag, value] : given) {
		const std::string target = table.canonical.get(flag, flag);
		if(!parsed.flags.has(target)) parsed.flags.set(target, value);
	}
	if(spec["records"].truthy()) dropCopiedQuotes(spec, parsed.flags);
	return parsed;
}

Strings argParser::flagSpellings(const Json& spec) {
	return tableOf(spec).all();
}

Strings argParser::visibleFlags(const Json& spec) {
	Strings flags;
	for(const auto& [name, definition] : spec["params"].fields()) {
		if(definition["hidden"].truthy()) continue;
		if(takesModeFlag(definition)) flags.push_back(definition["flag"].text());
		if(isFlag(definition["cli"].text()) && !definition.has("when")) flags.push_back(definition["cli"].text());
	}
	return flags;
}

std::string argParser::optionsHelp(const Json& spec) {
	std::string help;
	for(const auto& [name, definition] : spec["params"].fields()) {
		if(definition["hidden"].truthy() || definition.has("when")) continue;
		const std::string description = definition["description"].text();
		if(takesModeFlag(definition)) {
			help += optionRow(modeFlagLabel(definition), description);
		} else if(isFlag(definition["cli"].text())) {
			help += optionRow(flagLabel(definition), description);
		}
	}
	if(help.empty()) return "";
	return "options:\n" + help;
}
