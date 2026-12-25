#include "argParser.h"
#include "commands.h"
#include "decodedFile.h"
#include "encoding.h"
#include "fail.h"
#include "fileProbe.h"
#include "files.h"
#include "ftReport.h"
#include "jsonErrorLocator.h"
#include "jsonPath.h"
#include "jsonShape.h"
#include "orderedMap.h"
#include "prettyJson.h"
#include "process.h"
#include "shownPath.h"
#include "whereGrammar.h"
#include "wording.h"

#include <algorithm>
#include <unordered_set>

namespace {
	const std::string USAGE = "usage: ft json [--path <path> [--where <conditions>] [--pick <keys>]] [--depth <n>] <file>,"
		" or --stdin with the JSON on stdin";
	constexpr long long DEFAULT_DEPTH = 3;
	constexpr long long MAX_DEPTH = 50;
	constexpr long long MAX_BYTES = 67108864;
	constexpr std::size_t PRETTY_LINES = 200;
	constexpr std::size_t MATCHES_SHOWN = 100;
	// A selected value this short prints on its path's line.
	constexpr std::size_t INLINE_WIDTH = 100;
	// What a filtered answer cut short is narrowed by.
	const std::string REMEDY = "the path or the conditions";
	// Bytes of an invalid line shown either side of the error, for a minified document's one line.
	constexpr std::size_t SOURCE_WINDOW = 100;
	// What stands before the text of a source line: "   12 | ".
	constexpr std::size_t MARGIN = 8;

	struct jsonSource {
		std::string label;
		std::string text;
	};

	jsonSource sourceOf(const flagValues& flags, const Strings& positional) {
		if(flags.has("--stdin")) {
			if(!positional.empty()) fail(USAGE);
			return {"stdin", console::input()};
		}
		if(positional.size() != 1) fail(USAGE);
		const std::string& file = positional[0];
		// It says why a path is no file. A file may be open but deleted, as a shell's here-document, which it refuses.
		if(!files::isFile(file)) fileProbe::ofDecodedText(file);
		std::string label = shownPath::of(file);
		const long long size = files::size(file);
		if(size > MAX_BYTES) fail(label + " is " + byteSize::label(size) + "; ft json reads up to 64MB");
		const std::string howRead = decodedFile::howRead(file);
		if(!howRead.empty()) label += " (" + howRead + ")";
		return {label, decodedFile::text(file)};
	}

	std::string_view lineAt(std::string_view text, std::size_t start) {
		return text.substr(start, text.find('\n', start) - start);
	}

	struct sourceLine {
		std::string shown;
		// How many characters stand before the place in what is shown, the margin counted.
		std::size_t indent;
	};

	// "   12 | text" cut to a window around a place in the line, which may lie past its end. No character is cut in
	// two, and what is not UTF-8 is shown as U+FFFD.
	sourceLine windowOf(long long number, std::string_view line, std::size_t place) {
		const std::size_t cut = place + 1 - std::min(place + 1, SOURCE_WINDOW);
		const std::size_t start = utf8Text::charStart(line, std::min(cut, line.size()));
		const std::size_t end = utf8Text::charStart(line, std::min(cut + 2 * SOURCE_WINDOW, line.size()));
		const std::size_t split = std::clamp(place, start, end);
		std::string shown = encoding::scrubbed(line.substr(start, split - start));
		if(cut > 0) shown = "…" + shown;
		const std::size_t indent = MARGIN + encoding::length(shown);
		shown += text::trimRight(encoding::scrubbed(line.substr(split, end - split)), "\r");
		return {text::padLeft(std::to_string(number), 5) + " | " + shown + "\n", indent};
	}

	void emitInvalid(const std::string& label, std::string_view text, const std::string& reason) {
		const std::optional<jsonErrorLocator::problem> problem = jsonErrorLocator::find(text);
		if(!problem) {
			ftReport::verdict(label + " is not valid JSON: " + reason);
			return;
		}
		const long long line = static_cast<long long>(problem->line);
		const std::size_t lineStart = problem->lineStart;
		const std::size_t place = problem->offset - lineStart;
		ftReport::verdict(label + " is not valid JSON: " + problem->text());
		if(line > 1) {
			// A rfind that finds none is the largest number, which one more makes 0.
			const std::size_t previousStart = text.substr(0, lineStart - 1).rfind('\n') + 1;
			ftReport::label(windowOf(line - 1, lineAt(text, previousStart), place).shown);
		}
		const sourceLine shown = windowOf(line, lineAt(text, lineStart), place);
		ftReport::label(shown.shown + std::string(shown.indent, ' ') + "^\n");
	}

	// The value pretty-printed, cut after PRETTY_LINES lines with a count of the rest.
	std::string pretty(jsonValue value) {
		const prettyJson written(value, PRETTY_LINES);
		if(written.linesLeftOut() == 0) return written.text();
		return written.text() + "… " + quantity::of(written.linesLeftOut(), "more line", "more lines")
			+ "; narrow the path\n";
	}

	// One line a next step reads: a string as itself, anything else as compact JSON.
	std::string raw(jsonValue value) {
		if(value.isText() && value.text().find_first_of("\r\n") == text::npos) return std::string(value.text()) + "\n";
		return jsonShape::encoded(value.copy()) + "\n";
	}

	void noteUnshown(std::size_t count, const std::string& remedy) {
		if(count <= MATCHES_SHOWN) return;
		ftReport::note(quantity::of(count - MATCHES_SHOWN, "more value", "more values") + "; narrow " + remedy);
	}

	void emitMatches(const jsonPath::Found& found, const std::string& remedy) {
		std::size_t shown = 0;
		for(const auto& [path, value] : found) {
			if(shown == MATCHES_SHOWN) break;
			const std::string compact = jsonShape::encoded(value.copy());
			if(compact.size() <= INLINE_WIDTH) {
				ftReport::row(jsonPath::shown(path) + " = " + compact + "\n", raw(value));
			} else {
				ftReport::row(jsonPath::shown(path) + " =\n" + pretty(value), raw(value));
			}
			shown++;
		}
		noteUnshown(found.size(), remedy);
	}

	// " (46 number, 13 null)", '' for values of one type. Measured: Haiku 5.5 counted the nulls among 59 values by eye.
	std::string typesCounted(const jsonPath::Found& found) {
		orderedMap<std::string, long long> counts;
		for(const auto& [path, value] : found) counts[std::string(jsonShape::type(value))]++;
		if(counts.size() < 2) return "";
		Strings parts;
		for(const auto& [type, count] : counts) parts.push_back(std::to_string(count) + " " + type);
		return " (" + text::join(", ", parts) + ")";
	}

	int emitPath(jsonValue document, const std::string& path) {
		const std::vector<jsonPath::step> steps = jsonPath::steps(path);
		const jsonPath::selection selected = jsonPath::select(document, steps);
		if(!selected.problem.empty()) return ftReport::noResult(path + ": " + selected.problem);
		if(!jsonPath::branches(steps)) {
			const jsonValue only = selected.found.front().second;
			std::string kind(jsonShape::type(only));
			if(only.isObject() || only.isList()) kind = jsonShape::headline({only});
			ftReport::verdict(path + ": " + kind);
			ftReport::row(pretty(only), raw(only));
			return FT_OK;
		}
		ftReport::verdict(path + ": " + quantity::of(selected.found.size(), "value", "values")
			+ typesCounted(selected.found));
		emitMatches(selected.found, "the path");
		return FT_OK;
	}

	struct keyFilter {
		std::string text;
		std::vector<jsonPath::step> steps;
		whereGrammar::condition condition;
		notedCells noted = {};
	};

	std::vector<keyFilter> filtersOf(const Strings& conditions) {
		std::vector<keyFilter> filters;
		for(const std::string& text : conditions) {
			const whereGrammar::condition condition = whereGrammar::parsed(text, "key");
			filters.push_back({text, jsonPath::steps(condition.name), condition});
		}
		return filters;
	}

	// Whether one condition holds for a value. It compares a string as itself and anything else as compact JSON (true,
	// 4.5, null). A key the value lacks equals nothing, so only != and !~ hold for it; a key path that reaches several
	// values holds when any of them does.
	bool holdsFor(jsonValue value, keyFilter& filter) {
		const jsonPath::Found cells = jsonPath::select(value, filter.steps).found;
		if(cells.empty()) return filter.condition.op == "!=" || filter.condition.op == "!~";
		return std::any_of(cells.begin(), cells.end(), [&](const auto& cell) {
			if(cell.second.isText()) return filter.noted.passes(cell.second.text(), filter.condition);
			return filter.noted.passes(jsonShape::encoded(cell.second.copy()), filter.condition);
		});
	}

	// The values every condition holds for.
	jsonPath::Found passing(const jsonPath::Found& found, std::vector<keyFilter>& filters) {
		jsonPath::Found kept;
		for(const auto& [at, one] : found) {
			const bool passes = std::all_of(filters.begin(), filters.end(),
				[&](keyFilter& filter) { return holdsFor(one, filter); });
			if(passes) kept[at] = one;
		}
		return kept;
	}

	// What there is to say of the values the conditions looked at.
	Strings notedWords(const std::vector<keyFilter>& filters) {
		Strings each;
		for(const keyFilter& filter : filters) {
			const Strings words = filter.noted.words(filter.text, filter.condition, "value", "values");
			each.insert(each.end(), words.begin(), words.end());
		}
		return each;
	}

	// A key of pick.
	struct pickedKey {
		std::string text;
		std::vector<jsonPath::step> steps;
		// What the values kept have there.
		jsonPath::Found values = {};
		// How many of the values kept have nothing there, and why the first has not.
		std::size_t lacking = 0;
		std::string problem = "";
	};

	// The keys of pick, a line each, as a list comes from the MCP, or joined by commas. A key in quotes, as in
	// ["x,y"], may hold either.
	Strings picksIn(const std::string& given) {
		if(given.empty()) return {};
		Strings picks(1);
		bool isQuoted = false;
		bool isEscaped = false;
		for(const char character : given) {
			if(!isQuoted && (character == ',' || character == '\n')) {
				picks.emplace_back();
				continue;
			}
			picks.back() += character;
			if(character == '"' && !isEscaped) isQuoted = !isQuoted;
			isEscaped = isQuoted && character == '\\' && !isEscaped;
		}
		for(std::string& pick : picks) pick = text::trim(pick);
		return picks;
	}

	std::vector<pickedKey> picksFrom(const std::string& given, const jsonPath::Found& kept) {
		std::vector<pickedKey> picks;
		for(const std::string& text : picksIn(given)) picks.push_back({text, jsonPath::steps(text)});
		for(pickedKey& pick : picks) {
			for(const auto& [at, one] : kept) {
				const jsonPath::selection selected = jsonPath::select(one, pick.steps, at);
				for(const auto& [path, value] : selected.found) pick.values[path] = value;
				if(!selected.found.empty()) continue;
				if(pick.lacking == 0) pick.problem = selected.problem;
				pick.lacking++;
			}
		}
		return picks;
	}

	// "2 values, none with zz: no key "zz" in a[0]; its keys: x" when no value has any of the keys; else ''.
	std::string nothingPicked(const std::vector<pickedKey>& picks, std::size_t keptCount) {
		Strings names;
		for(const pickedKey& pick : picks) {
			if(pick.lacking < keptCount) return "";
			names.push_back(pick.text);
		}
		if(names.empty()) return "";
		return quantity::of(keptCount, "value", "values") + ", none with "
			+ text::join(" or ", names) + ": " + picks[0].problem;
	}

	// The verb for so many of some values.
	std::string haveWord(std::size_t count) {
		if(count == 1) return " has ";
		return " have ";
	}

	void noteLacking(const std::vector<pickedKey>& picks, std::size_t keptCount) {
		for(const pickedKey& pick : picks) {
			if(pick.lacking == 0) continue;
			std::string words = std::to_string(pick.lacking) + " of "
				+ quantity::of(keptCount, "value", "values") + haveWord(pick.lacking) + "no " + pick.text;
			if(pick.lacking == keptCount) words = "no value has " + pick.text + ": " + pick.problem;
			ftReport::note(words);
		}
	}

	bool isOneKey(const pickedKey& pick) {
		return pick.steps.size() == 1 && pick.steps[0].to == jsonPath::kind::KEY;
	}

	// The paths that the picks of more than one key reach in the values shown.
	std::unordered_set<std::string> pathsPicked(const jsonPath::Found& kept, const std::vector<pickedKey>& picks) {
		std::unordered_set<std::string> paths;
		std::size_t shown = 0;
		for(const auto& [at, one] : kept) {
			if(shown == MATCHES_SHOWN) break;
			for(const pickedKey& pick : picks) {
				if(isOneKey(pick)) continue;
				for(const auto& [within, value] : jsonPath::select(one, pick.steps).found) paths.insert(within);
			}
			shown++;
		}
		return paths;
	}

	// Each kept value as an object of the keys asked for alone, a line each. A key is named as it is in the document,
	// but for a key "a.b" beside the path a.b.
	void emitObjects(const jsonPath::Found& kept, const std::vector<pickedKey>& picks) {
		const std::unordered_set<std::string> paths = pathsPicked(kept, picks);
		std::size_t shown = 0;
		for(const auto& [at, one] : kept) {
			if(shown == MATCHES_SHOWN) break;
			Json object = Json::object();
			for(const pickedKey& pick : picks) {
				const jsonPath::Found found = jsonPath::select(one, pick.steps).found;
				const bool isNamedByKey = isOneKey(pick) && !paths.contains(pick.steps[0].key);
				for(const auto& [within, value] : found) {
					if(isNamedByKey) {
						object[pick.steps[0].key] = value.copy();
					} else {
						object[within] = value.copy();
					}
				}
			}
			const std::string line = jsonShape::encoded(object) + "\n";
			ftReport::row(jsonPath::shown(at) + " = " + line, line);
			shown++;
		}
		noteUnshown(kept.size(), REMEDY);
	}

	// The kept values whole, or their values at the keys picked.
	void emitKept(const jsonPath::Found& kept, const std::vector<pickedKey>& picks) {
		if(picks.empty()) {
			emitMatches(kept, REMEDY);
		} else if(picks.size() == 1) {
			emitMatches(picks[0].values, REMEDY);
		} else {
			emitObjects(kept, picks);
		}
	}

	[[noreturn]] void failWithoutPath(jsonValue document) {
		Strings lists;
		for(const auto& [name, value] : document.fields()) {
			if(value.isList()) lists.push_back(jsonPath::keyPath("", name));
		}
		const std::string wanted = "where and pick read the values a path selects; give path too";
		if(lists.empty()) fail(wanted + ", as in path=\"a.b[*]\": the document holds no list at its top");
		fail(wanted + ", as in path=\"" + lists[0] + "[*]\"; the lists at the document's top: " + briefList::of(lists));
	}

	// The path whose values where and pick read: every item of a list, also when the path given stops at the list, or
	// none is given and the document is one.
	std::string itemsPath(jsonValue document, const std::string& given) {
		if(given.empty() || given == "$") {
			if(document.isList()) return "[*]";
			failWithoutPath(document);
		}
		const std::vector<jsonPath::step> steps = jsonPath::steps(given);
		if(jsonPath::branches(steps)) return given;
		const jsonPath::Found found = jsonPath::select(document, steps).found;
		if(found.empty() || !found.front().second.isList()) return given;
		return given + "[*]";
	}

	// The values the path selects that pass every condition, all of them without one: how many first, then each, or with
	// pick each one's values at those keys, the line a next step reads (a url, a path).
	int emitFiltered(jsonValue document, const flagValues& flags) {
		const std::string path = itemsPath(document, flags.text("--path"));
		const jsonPath::selection selected = jsonPath::select(document, jsonPath::steps(path));
		if(!selected.problem.empty()) return ftReport::noResult(path + ": " + selected.problem);
		if(selected.found.empty()) return ftReport::noResult(path + ": an empty list");
		Strings conditions;
		if(flags.has("--where")) conditions = whereGrammar::conditionsIn(flags.text("--where"), whereGrammar::anyName);
		std::vector<keyFilter> filters = filtersOf(conditions);
		const jsonPath::Found kept = passing(selected.found, filters);
		const std::string total = quantity::of(selected.found.size(), "value", "values");
		const std::string wanted = text::join(" and ", conditions);
		Strings noted = notedWords(filters);
		if(kept.empty()) {
			noted.insert(noted.begin(), path + ": none of " + total + " has " + wanted);
			return ftReport::noResult(text::join("; ", noted));
		}
		const std::vector<pickedKey> picks = picksFrom(flags.text("--pick"), kept);
		const std::string nothing = nothingPicked(picks, kept.size());
		if(!nothing.empty()) return ftReport::noResult(path + ": " + nothing);
		if(conditions.empty()) {
			ftReport::verdict(path + ": " + quantity::of(kept.size(), "value", "values"));
		} else {
			const std::string passed = std::to_string(kept.size()) + " of " + total;
			ftReport::verdict(path + ": " + passed + haveWord(kept.size()) + wanted);
		}
		emitKept(kept, picks);
		noteLacking(picks, kept.size());
		for(const std::string& words : noted) ftReport::note(words);
		return FT_OK;
	}

	class jsonCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::json() {
	return std::make_unique<jsonCommand>();
}

std::string jsonCommand::name() const {
	return "json";
}

std::string jsonCommand::summary() const {
	return "the shape of a JSON document, one part of it by path, or where it is invalid";
}

std::string jsonCommand::helpText() const {
	return USAGE + "\n\n"
		"Prints the structure, never the whole document: the top-level type, each key with its type\n"
		"and a sample value, array lengths and item types, nesting to --depth (default 3). The objects\n"
		"of an array are merged into one key list, a key missing from some marked (in 12 of 14).\n"
		"--path reads one part, pretty-printed and clipped: services[3].name, services[*].enabled,\n"
		"and ..photos[*] every photos array at any depth. --where keeps the values the path selects\n"
		"where every condition holds, in ft table's grammar (rating>=4,hidden!=true; a key may be a\n"
		"path, a missing key equals nothing), and counts them first. --pick hands on one key of each\n"
		"value kept (items[*] where enabled=true, pick path: the paths of the enabled items), or several\n"
		"(name,path) as one object a line. Both read the items of a list the path stops at, and with no\n"
		"path those of a document that is a list.\n"
		"Invalid JSON: the error with its line, column and the line itself, exit 2.\n\n"
		+ argParser::optionsHelp(spec());
}

Json jsonCommand::spec() const {
	return Json::object({
		{"tool", "json"},
		{"input", "stdin"},
		{"data", "path, headline; with path: the values, raw JSON"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"{dir}/data.json"})}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"--path", "missing", "{dir}/data.json"})}, {"expect", "noResult"}}),
		})},
		{"description", "The shape of a JSON file (jq keys): each key with type and sample, array lengths, to depth. "
			"path reads one part (a.b[3].c, a[*].b, ..key at any depth); where filters it (key=v, key>n), "
			"count first. Invalid JSON: the error and its line."},
		{"params", Json::object({
			{"file", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"terse", true},
				{"description", "The JSON file"}})},
			{"stdin", Json::object({{"type", "string"}, {"cli", "stdin"}, {"flag", "--stdin"},
				{"description", "JSON text, in place of file"}})},
			{"path", Json::object({{"type", "string"}, {"cli", "--path"}, {"placeholder", "path"},
				{"description", "a.b[3].c, a[*].b, ..key (any depth)"}})},
			{"where", Json::object({{"type", "string"}, {"cli", "--where"}, {"placeholder", "conditions"},
				{"description", "All must hold: key=v, key!=v, key~re, key>n, comma-joined"}})},
			{"pick", Json::object({{"type", Json::list({"string", "array"})}, {"cli", "--pick"}, {"placeholder", "key"},
				{"description", "These keys of each value alone"}})},
			{"depth", Json::object({{"type", "integer"}, {"cli", "--depth"}, {"placeholder", "n"},
				{"description", "Levels of the shape (default 3)"}})},
		})},
		{"requiredOneOf", Json::list({"file", "stdin"})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int jsonCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = parsed.flags;
	const jsonSource source = sourceOf(flags, parsed.positional);
	const std::string_view text = encoding::withoutMark(source.text);
	const bool hasBom = text.size() < source.text.size();
	const jsonDocument document = jsonDocument::parse(text);
	if(!document.problem().empty()) {
		emitInvalid(source.label, text, document.problem());
		return FT_NO_MATCH;
	}
	if(flags.has("--where") || flags.has("--pick")) return emitFiltered(document.root(), flags);
	if(flags.has("--path")) return emitPath(document.root(), flags.text("--path"));
	long long depth = DEFAULT_DEPTH;
	if(flags.has("--depth")) depth = positiveNumber::from(flags.text("--depth"), "--depth", MAX_DEPTH);
	ftReport::verdict(source.label + ": " + jsonShape::headline({document.root()}) + " ("
		+ byteSize::label(static_cast<long long>(text.size())) + ")");
	if(hasBom) ftReport::note("it starts with a UTF-8 BOM, which strict parsers refuse");
	jsonShape shape(depth);
	shape.emitChildren({document.root()}, "", 1);
	shape.finish();
	return FT_OK;
}
