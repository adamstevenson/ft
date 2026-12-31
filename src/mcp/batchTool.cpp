#include "batchTool.h"

#include "editAdvice.h"
#include "fail.h"
#include "files.h"
#include "ftCall.h"
#include "ftProgram.h"
#include "givenValue.h"
#include "hash.h"
#include "jsonErrorLocator.h"
#include "pastedJson.h"
#include "regex.h"
#include "schemaTypes.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>
#include <unordered_map>

namespace {
	Json switchesNamed(const Strings& names) {
		Json properties = Json::object();
		for(const std::string& name : names) properties[name] = Json::object({{"type", "boolean"}});
		return properties;
	}

	// The keys the whole file map is most often wrapped under: the file set's two names and the schema's own word for a
	// map's keys. It is taken from under any other as well.
	const Strings MAP_WRAPPERS = {"files", "paths", "additionalProperties"};
	// The keys beside the files of the map.
	const Strings SWITCHES = {"dry", "expand", "allow_invalid"};
	const Strings CONTROLS = {"base", "dry", "expand", "allow_invalid", "edits"};
	const Strings EDIT_FIELDS = {"op", "anchor", "with", "hint", "all", "regex", "file"};
	constexpr std::size_t SHOWN_BEFORE_PROBLEM = 60;
	// The room kept for the notes on what was left out of a long report.
	constexpr std::size_t CUT_NOTES_BYTES = 300;
	// How many edits a note on their unknown fields names.
	constexpr std::size_t MOST_EDITS_NAMED = 5;
	// JSON writes no byte of a text with more than these, as \u0001.
	constexpr std::size_t MOST_ESCAPED_BYTES = 6;
	// The switches of an edit, and those beside the files, as schemaTypes reads them.
	const Json EDIT_SWITCHES = switchesNamed({"all", "regex"});
	const Json CALL_SWITCHES = switchesNamed(SWITCHES);
	const std::string MAP_SHAPE = "{ \"<file>\": [ {op, anchor, with}, ... ] }";

	// A slash after a backslash of the text, itself written with one, which JSON drops.
	const std::string DROPPED_BACKSLASH = R"re(~"with"\s*:\s*"(?:[^"\\]|\\.)*?(?<!\\)((?:\\\\)+)\\/~s)re";
	// What follows a file's list when the next file was written inside the same string.
	const std::string NEXT_FILE = "~^.?\\s*,?\\s*\"([^\"\\n]{1,200})\"\\s*[:>]~s";
	// The first line of a failed edit in the reason ft gives for a file, and not of what it says besides.
	const std::string FAILED_EDIT = "~^  #\\d+ (?!besides that: )~m";

	struct batch {
		// The call's own, with a map given under some key laid out at the top.
		Json arguments;
		// Each edit with its file's whole path, in the order given.
		Json::List edits;
		Strings files;
		// How many edits each file has so far, by its whole path.
		std::unordered_map<std::string, std::size_t> editCounts;
		// The files given with an empty list of operations, by their whole paths.
		Strings emptied;
		// Those of them that no edit of the call is for, as the report lists what failed.
		Json::List refused;
		// What is said of the fields no edit has, each with the edits that gave them.
		orderedMap<std::string, Strings> unusedFields;
		// How the call was read where it was not as described.
		Strings notes;

		// The file as the call names it, for a refusal, and its whole path.
		void add(Json edit, const std::string& given, const std::string& file);
	};

	bool isTrueOrFalse(const Json& value) {
		if(value.isBool()) return true;
		return value.isText() && text::isOneOf(text::lower(text::trim(value.text())), {"true", "false"});
	}

	// Whether the name is one of a switch written otherwise, as dry_run, dryRun and expandAll are.
	bool isLikeSwitch(const std::string& name) {
		static const std::string LIKE_SWITCH = "~^[\\s-]*(?:(?:is|do|as)[\\s_-]?)?"
			"(?:dry|expand|allow[\\s_-]?invalid|preview|simulate)~i";
		return regex::matches(LIKE_SWITCH, name);
	}

	bool isOff(const Json& value) {
		if(value.isText()) return text::lower(text::trim(value.text())) == "false";
		return value.isNull() || value == Json(false);
	}

	// One passed over could be the caller's way to ask that nothing be written.
	void refuseStrangeSwitches(const Json& edit, const std::string& label) {
		for(const auto& [name, value] : edit.fields()) {
			if(text::isOneOf(name, SWITCHES) && !isOff(value)) {
				fail(label + ": " + name + " is a switch of the whole call; give it beside the files");
			}
			if(text::isOneOf(name, SWITCHES) || text::isOneOf(name, EDIT_FIELDS)) continue;
			if(!isTrueOrFalse(value) && !(isLikeSwitch(name) && value.truthy())) continue;
			fail(label + ": there is no '" + name + "'; the switches of an edit are all and regex, those of the call "
				+ text::join(", ", SWITCHES));
		}
	}

	// What is said of the fields an edit does not have, '' for none. A switch that is off asked for nothing.
	std::string unusedFieldWords(const Json& edit) {
		Strings unused;
		for(const auto& [name, value] : edit.fields()) {
			if(value.isNull() || text::isOneOf(name, SWITCHES) || text::isOneOf(name, EDIT_FIELDS)) continue;
			if(isLikeSwitch(name) && !value.truthy()) continue;
			unused.push_back(name);
		}
		if(unused.empty()) return "";
		if(unused.size() == 1) return unused[0] + " is no field of an edit and was not used";
		return briefList::of(unused) + " are no fields of an edit and were not used";
	}

	void checkEdit(const Json& edit, const std::string& label) {
		const std::string op = edit["op"].text();
		if(op.empty()) fail(label + " needs an 'op', replace or delete");
		if(op != "replace" && op != "delete") fail(label + " has unknown op '" + op + "' — use replace or delete");
		// Every ft miss that was not spec ambiguity came through a line number, none through an anchor.
		if(!edit["start"].isNull() || !edit["end"].isNull()) {
			fail(label + ": line addressing (start/end) is not available through ft_batch — anchor the edit on the "
				"line's text copied verbatim" + toolMentions::advice(" from ft_show")
				+ ", and pin a repeated line with hint=<its line number>");
		}
		if(!edit["at"].isNull()) {
			fail(label + ": there is no 'at' — anchor on the line beside the place, and give it again in 'with' "
				"together with the new lines");
		}
		if(!edit["anchor"].isText() || edit["anchor"].text().empty()) {
			fail(label + " needs an 'anchor', the exact text at the edit site; for a blank line, that is the text above or "
				"below it with the line breaks between");
		}
		if(op == "delete" && !edit["with"].text().empty()) {
			fail(label + ": op=delete takes the anchor out and has no 'with'; op=replace puts 'with' in the anchor's place");
		}
		if(op == "replace" && !edit["with"].isText()) {
			fail(label + " (replace) needs a 'with' payload, the text to put in the anchor's place; to take the anchor out, "
				"op=delete needs none");
		}
		const Json& hint = edit["hint"];
		if(!hint.isNull() && (!hint.isInteger() || hint.integer() < 1)) fail(label + ": hint must be a 1-based line number");
		if(!hint.isNull() && edit["all"].truthy()) {
			fail(label + ": all=true takes every match and hint pins one; give one of the two");
		}
		refuseStrangeSwitches(edit, label);
	}

	// ft batch reads the path from a line of its input, which it trims.
	void refuseUnreadablePath(const std::string& path) {
		if(!text::contains(path, "\n") && text::trim(path) == path) return;
		fail("ft_batch cannot edit " + Json(path).plain() + ", as its path holds a line break or ends in a blank; "
			"rename it first — nothing was written");
	}

	void batch::add(Json edit, const std::string& given, const std::string& file) {
		refuseUnreadablePath(file);
		const std::size_t number = ++editCounts[file];
		const std::string label = given + " edit #" + std::to_string(number);
		const std::string problem = schemaTypes::readScalars(edit, EDIT_SWITCHES);
		if(!problem.empty()) fail(label + ": " + problem);
		checkEdit(edit, label);
		const std::string unused = unusedFieldWords(edit);
		if(!unused.empty()) unusedFields[unused].push_back(label);
		edit["file"] = file;
		edits.push_back(edit);
		if(number == 1) files.push_back(file);
	}

	// Whether the value is one operation, also one that lacks its op.
	bool isOperation(const Json& value) {
		return !value["op"].isNull() || value["anchor"].isText() || value["with"].isText();
	}

	// One operation where a list of them is meant is that list.
	Json listedOps(const Json& given) {
		const Json ops = pastedJson::orDecoded(given);
		if(isOperation(ops)) return Json::list({ops});
		return ops;
	}

	// The form a model sometimes falls back to: a flat 'edits' list, each operation with its own 'file'.
	void addFlatEdits(const Json& arguments, batch& batch) {
		if(arguments["edits"].isNull()) return;
		const Json flat = listedOps(arguments["edits"]);
		if(!givenValue::isGroup(flat)) fail("'edits' must be an array of operations, each with its own 'file'");
		for(const Json& given : givenValue::list(flat)) {
			const Json edit = pastedJson::orDecoded(given);
			if(!edit["file"].isText()) fail("a flat 'edits' entry needs a 'file' path");
			batch.add(edit, edit["file"].text(), ftCall::resolvedPath(edit["file"], arguments["base"], "edit file"));
		}
	}

	// The text up to where it stops being JSON, its end only when it is long.
	std::string shownUpTo(std::string_view json, std::size_t offset) {
		std::size_t start = 0;
		if(offset > SHOWN_BEFORE_PROBLEM) start = utf8Text::charStart(json, offset - SHOWN_BEFORE_PROBLEM);
		std::string shown = std::string(json.substr(start, offset - start));
		if(start > 0) shown = "…" + shown;
		return shown;
	}

	// The file that a text goes on with after the list of the one it was given for, '' for none.
	std::string nextFileIn(const std::string& json, std::size_t listEnd) {
		const std::size_t start = listEnd - std::min<std::size_t>(listEnd, 1);
		const std::optional<regex::match> next = regex::first(NEXT_FILE, std::string_view(json).substr(start));
		if(!next) return "";
		return (*next)[1];
	}

	// Names what was wrong with a text that did not decode, and where, for a refusal. A client hands a list that is no
	// JSON on as the text it was given. Measured: Haiku sent the same broken text three times when only told that it was
	// not valid.
	std::string jsonProblem(const Json& value) {
		if(!value.isText()) return "";
		// Raw control characters are read as they are meant (pastedJson), so they are not what is wrong.
		std::string json = value.text();
		std::ranges::replace_if(json, [](unsigned char byte) { return byte < ' '; }, ' ');
		const std::optional<jsonErrorLocator::problem> problem = jsonErrorLocator::find(json);
		if(!problem) return "";
		const std::string next = nextFileIn(json, problem->offset);
		if(text::contains(problem->reason, "more text after") && !next.empty()) {
			return " — the list in this string ends before \"" + next + "\", which was written inside it: each file is a "
				"parameter of its own, with its own list";
		}
		return " — the string given is not valid JSON: " + problem->reason + ", right after: "
			+ shownUpTo(json, problem->offset)
			+ "\nInside a JSON string a quote of the text is written \\\" and a backslash of the text \\\\";
	}

	std::string quoted(const std::string& key) {
		return "\"" + key + "\"";
	}

	// Whether the value is a file's list of operations or one of them, as they are or as JSON.
	bool isFileEntry(const Json& value) {
		const Json ops = pastedJson::orDecoded(value);
		return ops.isList() || (ops.isObject() && (ops.size() == 0 || isOperation(ops)));
	}

	// Whether the value is a map keyed by file path, each value such an entry: the shape of the whole batch.
	bool isFileMap(const Json& value) {
		return value.size() > 0 && value.isObject() && std::ranges::all_of(value.fields(), [](const auto& field) {
			return isFileEntry(field.second);
		});
	}

	// Names the first field that keeps an object from being such a map, for a refusal; '' for any other value.
	std::string strayFieldWords(const Json& value) {
		for(const auto& [name, held] : value.fields()) {
			if(isFileEntry(held)) continue;
			const std::string start = "; nothing was written: " + quoted(name) + " inside it ";
			if(text::isOneOf(name, CONTROLS)) return start + "goes beside the files, as a parameter of its own";
			return start + "holds no list of operations" + jsonProblem(held);
		}
		return "";
	}

	// Adds the fields of the map found under a key to the arguments.
	void layOut(Json& arguments, const Json& map, const std::string& key) {
		for(const auto& [name, value] : map.fields()) {
			const Json& own = std::as_const(arguments)[name];
			if(own.isNull()) {
				arguments[name] = value;
				continue;
			}
			if(own == value) continue;
			if(text::isOneOf(name, CONTROLS)) {
				fail(quoted(name) + " inside " + quoted(key) + " differs from the one the call runs with; give it as a "
					"parameter of its own — nothing was written");
			}
			fail(quoted(name) + " is given twice in one call; give each file once, with all its edits — nothing was "
				"written");
		}
	}

	void takeApart(batch& batch) {
		const Json given = batch.arguments;
		for(const auto& [file, value] : given.fields()) {
			const Json held = pastedJson::filesRunTogether(file, value);
			if(held.isNull()) continue;
			batch.arguments.fields().erase(file);
			layOut(batch.arguments, held, file);
			Strings others = givenValue::keys(held);
			std::erase(others, file);
			batch.notes.push_back("the string of " + quoted(file) + " went on after its list with " + briefList::of(others)
				+ ", each of which was read as a parameter of its own");
		}
	}

	// A map under a path names its files from there, or from the base: a guess could write to another file so named.
	void refuseMapUnderPath(const std::string& key, const Json& map, const Json& base) {
		const bool areWhole = std::ranges::all_of(givenValue::keys(map), [](const std::string& name) {
			return text::startsWith(name, "/");
		});
		if(areWhole) return;
		const std::string path = ftCall::resolvedPath(key, base, "file " + quoted(key));
		if(files::isFile(path)) {
			fail(quoted(key) + " is a file, and takes an array of operations — nothing was written");
		}
		if(!text::contains(key, "/") && !files::isFolder(path)) return;
		fail(quoted(key) + " names a folder; give each file under it at the top level, by its whole path — nothing "
			"was written");
	}

	// Lays a whole map given under one key, as an object or as its JSON, out at the top. Measured: Haiku wraps the map so,
	// four calls in a row before giving up on the tool, and Sonnet 5 under names of its own.
	void unwrap(batch& batch) {
		const Json given = batch.arguments;
		for(const auto& [name, value] : given.fields()) {
			if(text::isOneOf(name, SWITCHES)) continue;
			const Json held = pastedJson::orDecoded(value);
			const bool isWrapper = text::isOneOf(name, MAP_WRAPPERS);
			const bool isEmptyMap = held.isObject() && held.size() == 0;
			if(isFileMap(held) || (isWrapper && isEmptyMap)) {
				if(!isWrapper && !text::isOneOf(name, CONTROLS)) {
					refuseMapUnderPath(name, held, given["base"]);
					batch.notes.push_back("the map under " + quoted(name) + " was read as the files of the call");
				}
				batch.arguments.fields().erase(name);
				layOut(batch.arguments, held, name);
			} else if(isWrapper && !held.isNull()) {
				if(!held.items().empty()) fail(quoted(name) + " must be a MAP keyed by file path, not a list of operations");
				fail(quoted(name) + " must be the map " + MAP_SHAPE + ", or that map as a JSON string" + jsonProblem(held)
					+ strayFieldWords(held));
			}
		}
	}

	// Tells of a backslash that was typed before a slash and did not arrive.
	void noteDroppedBackslashes(batch& batch) {
		for(const auto& [name, value] : std::as_const(batch.arguments).fields()) {
			if(!value.isText()) continue;
			const std::optional<regex::match> found = regex::first(DROPPED_BACKSLASH, value.textView());
			if(!found) continue;
			const std::string written = (*found)[1];
			batch.notes.push_back(name + ": a 'with' has " + written + "\\/ in its JSON, which is "
				+ quantity::of(written.size() / 2, "backslash", "backslashes")
				+ " and a slash, since \\/ is a plain slash there; for one backslash more write " + written + "\\\\/");
		}
	}

	// Whether a key with a plain value can only be a parameter that does not exist, and no file whose list went wrong.
	bool isStray(const std::string& name, const Json& value) {
		if(givenValue::isGroup(value) || name.find_first_of("./") != text::npos) return false;
		const std::string given = text::trim(value.text());
		return !text::startsWith(given, "[") && !text::startsWith(given, "{");
	}

	bool isSameFile(const std::string& one, const std::string& other) {
		return one == other || files::resolved(one).value_or(one) == files::resolved(other).value_or(other);
	}

	// An edit in the list of one file may name that file again.
	void refuseOtherFile(const Json& edit, const std::string& label, const std::string& path, const Json& base) {
		const Json& named = edit["file"];
		if(named.text().empty() || isSameFile(ftCall::resolvedPath(named, base, "edit file"), path)) return;
		fail("an edit under " + label + " names the file " + quoted(named.text()) + "; put it under its own file — "
			"nothing was written");
	}

	[[noreturn]] void refuseParameter(const std::string& name) {
		fail(quoted(name) + " is no parameter of ft_batch, so nothing was written; its switches are "
			+ text::join(", ", SWITCHES));
	}

	void addFileMap(batch& batch) {
		const Json arguments = batch.arguments;
		for(const auto& [file, given] : arguments.fields()) {
			if(text::isOneOf(file, CONTROLS)) continue;
			const Json ops = listedOps(given);
			const std::string label = quoted(file);
			if(isStray(file, ops)) {
				if(isTrueOrFalse(ops)) refuseParameter(file);
				batch.notes.push_back(label + " was left out: it holds no operations, and every key but "
					+ text::join(", ", CONTROLS) + " is a file path");
				continue;
			}
			if(!givenValue::isGroup(ops)) {
				fail(label + " was read as a file path, and must be an array of operations — the input is " + MAP_SHAPE
					+ jsonProblem(ops));
			}
			const std::string path = ftCall::resolvedPath(file, arguments["base"], "file " + label);
			if(ops.size() == 0) batch.emptied.push_back(path);
			for(const Json& edit : givenValue::list(ops)) {
				if(!givenValue::isGroup(edit)) fail("an operation under " + label + " is not an object");
				refuseOtherFile(edit, label, path, arguments["base"]);
				batch.add(edit, file, path);
			}
		}
	}

	// A file may stand in the map with an empty list and have its edits elsewhere in the call.
	void refuseEmptied(batch& batch) {
		for(const std::string& path : batch.emptied) {
			const bool isEdited = std::ranges::any_of(batch.files, [&](const std::string& file) {
				return isSameFile(file, path);
			});
			if(isEdited) continue;
			batch.refused.push_back(Json::object({{"file", path},
				{"reason", "its list of operations is empty; nothing was written to it"}}));
		}
	}

	// Reads every edit of the call. One that is malformed refuses all of them, which its refusal says: told of one file
	// alone, a model sends only that one again and the edits of the others are lost.
	void addEdits(batch& batch) {
		const std::optional<ftError> error = failureOf([&]() {
			addFlatEdits(std::as_const(batch.arguments), batch);
			addFileMap(batch);
		});
		if(!error) return;
		std::string message = error->message;
		if(!text::contains(message, "nothing was written")) message += " — nothing was written to any file";
		fail(message, error->exitCode);
	}

	void noteUnusedFields(batch& batch) {
		for(const auto& [words, edits] : batch.unusedFields) {
			batch.notes.push_back(briefList::of(edits, MOST_EDITS_NAMED) + ": " + words);
		}
	}

	// The base is no file of the map, so operations under it would be dropped.
	void refuseOperationsUnderBase(const Json& arguments) {
		const Json base = pastedJson::orDecoded(arguments["base"]);
		if(!givenValue::isGroup(base) || base.size() == 0) return;
		fail("base is the folder that relative paths start from, and takes no operations; a file of that name is given as "
			"./base — nothing was written");
	}

	// A map under a switch would turn the switch on and be lost itself.
	void refuseMapUnderSwitch(const Json& arguments) {
		for(const std::string& name : SWITCHES) {
			if(!givenValue::isGroup(pastedJson::orDecoded(arguments[name]))) continue;
			fail(name + " takes true or false; the map of files found under it belongs at the top level, beside " + name + ": "
				+ MAP_SHAPE);
		}
	}

	bool holdsOperations(const Json& value) {
		const Json ops = listedOps(value);
		return !ops.items().empty() && !ops.items().front()["op"].isNull();
	}

	// A key such as dry_run could be the caller's way to ask that nothing be written, whatever it holds. With
	// operations under it, it is a file of that name.
	void refuseMisspelledSwitches(const Json& arguments) {
		for(const auto& [name, value] : arguments.fields()) {
			if(text::isOneOf(name, CONTROLS) || name.find_first_of("./") != text::npos || !isLikeSwitch(name)) continue;
			if(!holdsOperations(value)) refuseParameter(name);
		}
	}

	void readSwitches(batch& batch) {
		const std::string problem = schemaTypes::readScalars(batch.arguments, CALL_SWITCHES);
		if(!problem.empty()) fail(problem + ", so nothing was written");
	}

	batch batchOf(const Json& arguments) {
		batch given;
		given.arguments = arguments;
		refuseMapUnderSwitch(arguments);
		refuseMisspelledSwitches(arguments);
		noteDroppedBackslashes(given);
		takeApart(given);
		unwrap(given);
		refuseOperationsUnderBase(std::as_const(given.arguments));
		refuseMisspelledSwitches(std::as_const(given.arguments));
		readSwitches(given);
		addEdits(given);
		refuseEmptied(given);
		noteUnusedFields(given);
		return given;
	}

	std::string freshBoundary(const Json::List& edits) {
		std::string content;
		for(const Json& edit : edits) content += edit["anchor"].text() + "\n" + edit["with"].text() + "\n";
		while(true) {
			const std::string boundary = "@@ft-" + hash::randomHex(6) + "@@";
			if(!text::contains(content, boundary)) return boundary;
		}
	}

	// How the anchor is found, as the words after the operation on its boundary line: 're', 're @7', 'all' or '@7'.
	std::string modifierOf(const Json& edit) {
		std::string modifier;
		if(edit["regex"].truthy()) modifier = " re";
		if(edit["all"].truthy()) return modifier + " all";
		if(edit["hint"].isNull()) return modifier;
		return modifier + " @" + edit["hint"].text();
	}

	std::string payloadOf(const Json::List& edits) {
		const std::string boundary = freshBoundary(edits);
		std::string payload;
		for(const Json& edit : edits) {
			payload += boundary + " " + edit["op"].text() + modifierOf(edit) + " in " + edit["file"].text() + "\n"
				+ edit["anchor"].text() + "\n";
			if(edit["op"].text() == "replace") payload += boundary + " with\n" + edit["with"].text() + "\n";
		}
		return payload + boundary + "\n";
	}

	// Lists the files refused here among those ft refused.
	void addRefused(Json& report, const Json::List& refused) {
		if(refused.empty()) return;
		report["status"] = "failure";
		for(const Json& file : refused) report["failed"].push(file);
	}

	// The files that ft took the edits of and that changed by them, or those that did not.
	Strings filesTaken(const Json& report, bool isChanged) {
		Strings names;
		for(const Json& file : report["written"].items()) {
			if(file["changed"].truthy() == isChanged) names.push_back(file["file"].text());
		}
		return names;
	}

	std::string partlyRefusedWords(const Json& report) {
		Strings names;
		for(const Json& file : report["failed"].items()) names.push_back(file["file"].text());
		const Strings unchanged = filesTaken(report, false);
		std::string besides;
		if(!unchanged.empty()) besides = "; " + briefList::of(unchanged) + " unchanged";
		return "REFUSED IN PART: NOTHING was written to " + briefList::of(names) + "; send each file under failed again "
			"with all its edits. " + quantity::of(filesTaken(report, true).size(), "file", "files") + " written" + besides
			+ ":";
	}

	// The reason up to the last line end within so many bytes, and how many failed edits are left out.
	std::string shortenedReason(const std::string& reason, std::size_t bytes) {
		if(reason.size() <= bytes) return reason;
		std::size_t end = reason.rfind('\n', bytes);
		if(end == text::npos) end = utf8Text::charStart(reason, bytes);
		const std::string kept = reason.substr(0, end);
		const long long hidden = regex::count(FAILED_EDIT, reason) - regex::count(FAILED_EDIT, kept);
		if(hidden <= 0) return kept + "\n  … the rest is not shown";
		return kept + "\n  … " + quantity::of(hidden, "more failure is", "more failures are") + " not shown";
	}

	// The entry of a file with as much of its reason as fits in so many bytes of JSON, which writes a text longer than
	// it is.
	Json withReasonCut(const Json& entry, std::size_t bytes) {
		const std::string reason = entry["reason"].text();
		std::size_t size = entry.plain().size();
		if(size <= bytes || reason.empty()) return entry;
		std::size_t room = std::min(reason.size(), bytes);
		Json shorter = entry;
		while(size > bytes && room > 0) {
			shorter["reason"] = shortenedReason(reason, room);
			size = shorter.plain().size();
			const std::size_t excess = size - std::min(size, bytes);
			room -= std::min(room, excess / MOST_ESCAPED_BYTES + 1);
		}
		return shorter;
	}

	// The report's list of files with as many of its entries as fit in the bytes left, at least one, whose reason is cut
	// when it alone is too long; those bytes are used up.
	Json firstEntries(const Json& entries, std::size_t& bytes) {
		Json kept = Json::list();
		for(const Json& entry : entries.items()) {
			Json shown = entry;
			if(kept.size() == 0) shown = withReasonCut(entry, bytes - std::min<std::size_t>(bytes, 1));
			const std::size_t size = shown.plain().size() + 1;
			if(size > bytes && kept.size() > 0) break;
			bytes -= std::min(size, bytes);
			kept.push(shown);
		}
		return kept;
	}

	// The answer in about so many bytes, its report still one line of JSON. The refused files come first, as they have to
	// be sent again.
	ftResult shortened(ftResult answer, Json report, std::size_t bytes) {
		const std::size_t besides = answer.text().size() - answer.body.size() + CUT_NOTES_BYTES;
		std::size_t left = bytes - std::min(bytes, besides);
		for(const char* list : {"failed", "written", "would_write"}) {
			const std::size_t total = std::as_const(report)[list].size();
			if(total == 0) continue;
			report[list] = firstEntries(std::as_const(report)[list], left);
			const std::size_t shown = std::as_const(report)[list].size();
			if(shown < total) {
				answer.notes.push_back(std::string(list) + " shows the first " + std::to_string(shown) + " of its "
					+ quantity::of(total, "file", "files") + ", which is what one answer holds");
			}
		}
		answer.body = report.plain();
		answer.within = nullptr;
		return answer;
	}

	ftResult answerWith(const Json& report, const Strings& notes) {
		ftResult answer;
		answer.body = report.plain();
		answer.notes = notes;
		if(report["status"] == Json("failure")) {
			answer.refusal = answer.body;
			answer.isRefused = filesTaken(report, true).empty();
			if(!answer.isRefused) answer.verdict = partlyRefusedWords(report);
		}
		answer.within = [answer, report](std::size_t bytes) { return shortened(answer, report, bytes); };
		return answer;
	}

	Strings commandFor(const Json& arguments, const Strings& paths) {
		Strings command;
		const std::string base = ftCall::shownBase(arguments["base"]);
		if(!base.empty()) command = {"--relative-to", base};
		givenValue::append(command, {"batch", "--json"});
		if(arguments["dry"].truthy()) command.push_back("--dry");
		if(arguments["allow_invalid"].truthy()) command.push_back("--allow-invalid");
		if(arguments["expand"].truthy()) command.push_back("--expand");
		givenValue::append(command, paths);
		return command;
	}

	// ft may print advisory notices (a loose match, a short boundary) before the JSON line, and "note: " lines (a file's
	// other names) after it, which follow it in the reply, also when some of the files were refused: the notes are on
	// those that were written.
	ftResult resultIn(const std::string& printed, const batch& batch) {
		std::string json;
		Strings notes = batch.notes;
		for(const std::string& line : text::split("\n", printed)) {
			if(json.empty()) {
				if(text::startsWith(line, "{")) json = line;
			} else if(text::startsWith(line, ftResult::NOTE_PREFIX)) {
				notes.push_back(line.substr(std::string_view(ftResult::NOTE_PREFIX).size()));
			}
		}
		Json report = Json::parse(json).value;
		if(std::as_const(report)["status"].isNull()) {
			if(printed.empty()) fail("ft batch produced no output");
			fail(printed);
		}
		addRefused(report, batch.refused);
		return answerWith(report, notes);
	}
}

Json::List batchTool::editsIn(const Json& arguments) {
	return batchOf(arguments).edits;
}

ftResult batchTool::run(const Json& arguments) {
	const batch batch = batchOf(arguments);
	if(batch.edits.empty()) fail("no operations given — the input is " + MAP_SHAPE);
	const process::result ran = ftProgram::run(commandFor(batch.arguments, batch.files), payloadOf(batch.edits));
	std::string printed = ran.output;
	if(!ran.errors.empty()) printed += "\n" + ran.errors;
	printed = editAdvice::asParameters(text::trimRight(text::trimLeft(printed, "\n")));
	if(ran.exit == FT_OK || ran.exit == FT_NO_MATCH) return resultIn(printed, batch);
	if(printed.empty()) fail("ft exited " + std::to_string(ran.exit));
	fail(printed);
}
