#include "ftCall.h"

#include "copiedQuotes.h"
#include "fail.h"
#include "files.h"
#include "ftProgram.h"
#include "givenPath.h"
#include "givenValue.h"
#include "orderedMap.h"
#include "pastedJson.h"
#include "regex.h"

#include <algorithm>

namespace {
	// A flag as a refusal names it: " (--force)" after the parameter's own name, or a word of its own.
	const std::string FLAG = "~ \\((--?[a-zA-Z][a-z-]*)\\)|(?<![^\\s(])(--?[a-zA-Z][a-z-]*)(?![\\w-])~";

	// "42999,38985"
	const std::string NUMBER_LIST = "~^\\s*\\d+(?:[\\s,]+\\d+)+\\s*$~";

	// The commands that change what a path names, or make it: a text that lists several paths is no list to them, as
	// "build log" may well be the one file meant while build and log are others.
	const Strings CHANGING = {"rm", "mv", "cp", "mkdir", "chmod", "replace", "link", "archive"};

	// A list of numbers with those that one text names, between commas or spaces, taken apart.
	Json numbersApart(const Json& given) {
		Json::List numbers;
		for(const Json& item : givenValue::list(given)) {
			if(!item.isText() || !regex::matches(NUMBER_LIST, item.text())) {
				numbers.push_back(item);
				continue;
			}
			for(const std::string& number : regex::split("~[\\s,]+~", text::trim(item.text()))) numbers.push_back(number);
		}
		return numbers;
	}

	bool isThere(const Json& base, const std::string& path) {
		const std::string resolved = givenPath::under(base.text(), path);
		return files::exists(resolved) || files::isLink(resolved);
	}

	Strings commaParts(const std::string& given) {
		Strings parts;
		for(const std::string& part : text::split(",", given)) {
			const std::string path = text::trim(part);
			if(!path.empty()) parts.push_back(path);
		}
		return parts;
	}

	// The path itself, or the several a text lists with commas or spaces between them.
	Json::List pathsIn(const Json& given, const Json& base) {
		if(!given.isText() || isThere(base, given.text())) return {given};
		const auto isPresent = [&](const std::string& part) { return isThere(base, part); };
		for(const Strings& parts : {commaParts(given.text()), regex::split("~\\s+~", given.text(), -1, false)}) {
			const bool isOneText = parts.size() == 1 && parts[0] == given.text();
			if(!parts.empty() && !isOneText && std::ranges::all_of(parts, isPresent)) return Json(parts).items();
		}
		return {given};
	}

	// Each flag of the tool's command line with the way its parameter is given.
	orderedMap<std::string, std::string> namesByFlag(const Json& parameters) {
		orderedMap<std::string, std::string> names;
		for(const auto& [name, definition] : parameters.fields()) {
			std::string flag = definition["cli"].text();
			if(definition.has("flag")) flag = definition["flag"].text();
			names[flag] = name;
			if(definition["type"] == Json("boolean")) names[flag] += "=true";
		}
		return names;
	}

	// Given is set and not an empty list. An empty text counts only where it can mean something (a positional such as
	// an empty replacement, a stdin payload); as a flag's value it is the same as absent.
	bool isPresent(const Json& value, const Json& definition) {
		if(value.isNull()) return false;
		if(givenValue::isGroup(value)) return value.size() > 0;
		if(!value.isText() || !value.text().empty()) return true;
		const std::string cli = definition["cli"].text();
		return cli == "positional" || cli == "stdin";
	}

	// The command line of an ft call as it is put together from a tool's parameters.
	class commandLine {
	public:
		commandLine(const Json& tool, const Json& arguments)
			: parameters(tool["params"]), arguments(arguments), verb(tool["command"].text()),
			partsPaths(!text::isOneOf(verb, CHANGING)) {
			requireParameters(tool["requiredOneOf"].texts());
			for(const auto& [name, definition] : parameters.fields()) add(name, definition);
		}

		Strings words() const {
			Strings words = {verb};
			givenValue::append(words, flags);
			words.push_back("--");
			givenValue::append(words, positionals);
			return words;
		}

		const std::string& stdinText() const { return input; }

		// "; "a,b" was read as one path: ..." for a refused call, '' when no path given names nothing and may list several.
		const std::string& listHint() const { return severalHint; }

	private:
		const Json& parameters;
		const Json& arguments;
		std::string verb;
		// Whether a text that lists several paths is taken apart.
		bool partsPaths;
		Strings flags;
		Strings positionals;
		std::string input;
		std::string severalHint;

		bool isGiven(const std::string& name) const {
			return isPresent(arguments[name], parameters[name]);
		}

		// Not given, or given as false, which leaves out a path as it does a switch.
		bool isLeftOut(const std::string& name) const {
			return !isGiven(name) || arguments[name] == Json(false);
		}

		void requireParameters(const Strings& oneOf) const {
			for(const auto& [name, definition] : parameters.fields()) {
				if(definition["required"].truthy() && !isGiven(name)) fail(name + " is required");
				if(!definition.has("needs") || isLeftOut(name)) continue;
				const std::string needed = definition["needs"].text();
				if(isLeftOut(needed)) fail(needed + " is required with " + name + ", so nothing ran");
			}
			if(oneOf.empty()) return;
			const bool hasOne = std::ranges::any_of(oneOf, [&](const std::string& name) { return isGiven(name); });
			if(!hasOne) fail(text::join(" or ", oneOf) + " is required");
		}

		// A 'command' parameter switches the ft command; a 'when' parameter counts only with its condition set.
		void add(const std::string& name, const Json& definition) {
			const std::string cli = definition["cli"].text();
			const Json& value = arguments[name];
			if(cli == "mcp") return;
			if(cli == "command") {
				if(value.truthy()) verb = definition["command"].text();
				return;
			}
			if(definition.has("when") && !arguments[definition["when"].text()].truthy()) {
				if(value.truthy()) fail(name + " works only with " + definition["when"].text() + "=true, so nothing ran");
				return;
			}
			if(!isGiven(name)) return;
			// One item beside the list it could stand in (grep's pattern beside matches) is one more line of that list.
			if(definition.has("joins") && isGiven(definition["joins"].text())) {
				addLines(name);
				return;
			}
			if(cli == "stdin") {
				addInput(name, definition, value);
			} else if(cli == "positional") {
				addPositional(name, definition, value);
			} else {
				addFlag(cli, name, definition, value);
			}
		}

		void addSwitch(const Json& definition) {
			if(definition.has("flag")) flags.push_back(definition["flag"].text());
		}

		void addLines(const std::string& name) {
			const Strings lines = givenValue::texts(arguments, name);
			if(arguments["multiline"].truthy()) refuseLineBreaks(name, lines);
			for(const std::string& line : lines) input += line + "\n";
		}

		// A pattern that may span lines means its line break, which would end it among the lines of the input.
		void refuseLineBreaks(const std::string& name, const Strings& lines) const {
			for(std::size_t index = 0; index < lines.size(); index++) {
				if(!text::contains(lines[index], "\n")) continue;
				std::string label = name;
				if(givenValue::isGroup(arguments[name])) label += "[" + std::to_string(index) + "]";
				fail(label + " holds a line break, which parts two patterns; write it as an escape, or give the text alone "
					"as pattern");
			}
		}

		// A JSON object in place of a list of lines ({"Accept": "application/json"}, the usual way to write request
		// headers) gives one "Name: value" line per key.
		void addInput(const std::string& name, const Json& definition, const Json& value) {
			if(!givenValue::isGroup(value) || !takesList(definition["type"])) {
				input += givenValue::text(arguments, name);
			} else if(value.isList()) {
				addLines(name);
			} else {
				for(const std::string& key : givenValue::keys(value)) input += key + ": " + givenValue::text(value, key) + "\n";
			}
			addSwitch(definition);
		}

		void addFlag(const std::string& flag, const std::string& name, const Json& definition, const Json& value) {
			const std::string type = definition["type"].text();
			if(type == "boolean") {
				if(value.truthy()) flags.push_back(flag);
				return;
			}
			std::string word;
			if(type == "integer") {
				word = std::to_string(value.integer());
			} else if(definition["path"].truthy()) {
				word = ftCall::resolvedPath(value, arguments["base"], name);
			} else if(value.isList() && takesList(definition["type"])) {
				word = text::join("\n", givenValue::texts(arguments, name));
			} else if(value.isList() && definition["commaList"].truthy()) {
				word = text::join(",", givenValue::texts(arguments, name));
			} else {
				word = givenValue::text(arguments, name);
			}
			givenValue::append(flags, {flag, word});
		}

		// Any other positional that is left out moves the ones after it to its place.
		static bool mayBeFalse(const Json& definition) {
			return definition.has("flag") || (definition["path"].truthy() && !definition["required"].truthy());
		}

		void addPositional(const std::string& name, const Json& definition, const Json& given) {
			if(given == Json(false) && mayBeFalse(definition)) return;
			addSwitch(definition);
			// A mode given as true (broken=true) is switched on, its values the call's other positionals.
			if(given == Json(true) && definition.has("flag")) return;
			Json value = given;
			if(definition.has("fields")) {
				value = pastedJson::orDecoded(given);
			} else if(definition["path"].truthy() && takesList(definition["type"])) {
				if(partsPaths) value = ftCall::separated(given, arguments["base"]);
				noteSeveral(value);
			} else if(definition["items"]["type"] == Json("integer")) {
				value = numbersApart(given);
			}
			requireOneText(name, definition, value);
			if(!givenValue::isGroup(value)) {
				addWord(name, definition, value);
				return;
			}
			std::size_t index = 0;
			for(const Json& item : givenValue::list(value)) {
				addWord(name + "[" + std::to_string(index++) + "]", definition, item);
			}
		}

		// The second item of a list would be read as the parameter after this one. A list of one is that one.
		static void requireOneText(const std::string& name, const Json& definition, const Json& value) {
			if(definition.has("fields") || takesList(definition["type"]) || !givenValue::isGroup(value)) return;
			if(value.isList() && value.size() == 1) return;
			std::string refusal = name + " must be text";
			if(definition.has("joins")) refusal += "; " + definition["joins"].text() + "=[...] takes several";
			fail(refusal);
		}

		static bool takesList(const Json& type) {
			return type.isList() || type == Json("array");
		}

		// The paths that a text which names nothing may list: any with commas between them, and those that are there
		// where the text was not taken apart for them.
		Strings severalIn(const Json& path) const {
			if(!partsPaths) {
				const Json::List present = pathsIn(path, arguments["base"]);
				if(present.size() > 1) return Json(present).texts();
			}
			const Strings parts = commaParts(path.text());
			if(parts.size() < 2 || text::contains(path.text(), "{") || isThere(arguments["base"], path.text())) return {};
			return parts;
		}

		void noteSeveral(const Json& paths) {
			for(const Json& path : givenValue::list(paths)) {
				const Strings parts = severalIn(path);
				if(parts.empty()) continue;
				severalHint = "; " + Json(path).plain() + " was read as one path: send several as a list, " + Json(parts).plain();
				return;
			}
		}

		void addWord(const std::string& label, const Json& definition, const Json& item) {
			if(definition.has("fields")) {
				addFields(label, definition, item);
			} else if(definition["path"].truthy() && item.isInteger()) {
				// A folder named 2024.
				positionals.push_back(wordOf(label, definition, item.text()));
			} else if(definition["type"] == Json("integer") || item.isInteger()) {
				positionals.push_back(std::to_string(item.integer()));
			} else {
				if(!item.isText()) fail(label + " must be a string");
				positionals.push_back(wordOf(label, definition, item));
			}
		}

		// An object item of a positional list ({from, to}) as its fields' values in the declared order.
		void addFields(const std::string& label, const Json& definition, const Json& item) {
			const Strings fields = definition["fields"].texts();
			if(!givenValue::isGroup(item)) fail(label + " must be an object {" + text::join(", ", fields) + "}");
			const bool hasEach = std::ranges::all_of(fields, [&](const std::string& field) { return item.has(field); });
			if(!hasEach) {
				fail(label + " takes {" + text::join(", ", fields) + "}, not {" + text::join(", ", givenValue::keys(item)) + "}"
					+ definition["fieldsHelp"].text());
			}
			for(const std::string& field : fields) {
				const Json& value = item[field];
				if(!value.isText() || value.text().empty()) fail(label + "." + field + " must be a non-empty string");
				positionals.push_back(wordOf(label + "." + field, definition, value));
			}
		}

		std::string wordOf(const std::string& label, const Json& definition, const Json& value) const {
			if(!definition["path"].truthy()) return value.text();
			return ftCall::resolvedPath(value, arguments["base"], label);
		}
	};

	std::string joinedPath(const std::string& path, const Json& base, const std::string& label) {
		if(path[0] == '/') return path;
		if(base.isNull()) {
			fail(label + " path '" + path + "' is relative and no base was given to resolve it against, so pass an "
				"ABSOLUTE path, or pass base=<your working directory>");
		}
		if(!base.isText() || !text::startsWith(base.text(), "/")) fail("base must be an absolute path starting with /");
		return givenPath::under(base.text(), path);
	}

	// A path quoted twice ("\"a.txt\"") or a JSON list sent as one string ('["a.txt"]') names a file nobody
	// meant, and a write would create it. Refused, naming the path meant, unless that very name exists. Brackets that
	// hold no JSON list are a name's own ([id]) or a glob's ([ab]*.[ch]).
	void refuseWrappedPath(const std::string& path, const std::string& resolved, const std::string& label) {
		const std::string quotes = "\"'`";
		const bool isQuoted = quotes.find(path.front()) != text::npos || quotes.find(path.back()) != text::npos;
		Json listed;
		if(path.front() == '[' && path.back() == ']') listed = Json::parse(path).value;
		const bool isListed = listed.isList();
		if((!isQuoted && !isListed) || files::exists(resolved) || files::isLink(resolved)) return;
		if(listed.size() > 1) {
			fail(label + " path " + path + " is a JSON list in one string, so nothing ran: pass the paths as a list, "
				"not a string");
		}
		const std::string meant = text::trim(text::trim(path, "[]"), "\"'` ");
		fail(label + " path " + path + " holds stray quotes or brackets, so nothing ran: pass " + Json(meant).plain());
	}

	// The folder ft is told the call works in. No path is shown shorter for a base of /, but a command that works in its
	// caller's folder must not take the server's own for it.
	std::string callerFolderOf(const Json& base) {
		if(base.isText() && givenPath::tidy(base.text()) == "/") return "/";
		return ftCall::shownBase(base);
	}

	bool isRefusal(const ftResult& result) {
		return result.exit == FT_ERROR && result.verdict.empty();
	}
}

ftResult ftCall::answer(const Json& tool, const Json& arguments) {
	const ftResult result = outcome(tool, arguments);
	requireAnswer(result, tool["okExits"]);
	return result;
}

ftResult ftCall::outcome(const Json& tool, const Json& arguments) {
	const copiedQuotes::reading read = copiedQuotes::unquoted(tool["params"], arguments);
	const commandLine line(tool, read.values);
	ftResult result = recorded(callerFolderOf(read.values["base"]), line.words(), line.stdinText());
	givenValue::append(result.notes, read.notes);
	nameParameters(result, tool["params"]);
	if(isRefusal(result)) result.body = text::trimRight(result.body) + line.listHint();
	return result;
}

// Only a call that never came to an answer: the output of a failed test run may hold flags of its own.
void ftCall::nameParameters(ftResult& result, const Json& parameters) {
	if(!isRefusal(result)) return;
	const orderedMap<std::string, std::string> names = namesByFlag(parameters);
	result.body = regex::replaceEach(FLAG, [&](const regex::match& found) -> std::string {
		const std::string* name = names.find(found[1] + found[2]);
		if(name == nullptr) return found[0];
		if(!found[1].empty()) return "";
		return *name;
	}, result.body);
}

Json ftCall::separated(const Json& paths, const Json& base) {
	Json::List separate;
	for(const Json& path : givenValue::list(paths)) {
		for(const Json& part : pathsIn(path, base)) separate.push_back(part);
	}
	if(!givenValue::isGroup(paths) && separate.size() == 1) return paths;
	return separate;
}

ftResult ftCall::recorded(const std::string& shownBase, const Strings& command, const std::string& input) {
	Strings words;
	if(!shownBase.empty()) words = {"--relative-to", shownBase};
	givenValue::append(words, command);
	const ftProgram::answer answer = ftProgram::recorded(words, input);
	return ftResult::fromRecord(answer.record, text::trimRight(answer.errors));
}

void ftCall::requireAnswer(const ftResult& result, const Json& okExits) {
	const Json::List& accepted = okExits.items();
	if(result.noResult || std::ranges::find(accepted, Json(result.exit)) != accepted.end()) return;
	if(result.exit == FT_OK) return;
	const std::string said = text::trim(result.text());
	if(said.empty()) fail("ft exited " + std::to_string(result.exit));
	fail(said);
}

std::string ftCall::shownBase(const Json& base) {
	if(!base.isText() || !text::startsWith(base.text(), "/")) return "";
	return text::trimRight(base.text(), "/");
}

std::string ftCall::resolvedPath(const Json& path, const Json& base, const std::string& label) {
	if(!path.isText() || path.text().empty()) fail(label + " path must be a non-empty string");
	const std::string resolved = joinedPath(path.text(), base, label);
	refuseWrappedPath(path.text(), resolved, label);
	return resolved;
}
