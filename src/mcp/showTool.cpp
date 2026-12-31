#include "showTool.h"

#include "fail.h"
#include "files.h"
#include "ftCall.h"
#include "givenValue.h"
#include "orderedMap.h"
#include "pastedJson.h"
#include "pathGlob.h"
#include "regex.h"
#include "replyBudget.h"
#include "schemaTypes.h"
#include "settingsDrift.h"
#include "shortenedRead.h"
#include "shownPath.h"
#include "toolMentions.h"

#include <algorithm>
#include <unordered_set>

const Strings showTool::SINGLE_FILE_OPTIONS = {"start", "end", "around", "from", "to", "last", "bytes", "hex"};

namespace {
	// What a session's first map answer ends with, so a model reading only the map knows how to get the content.
	std::string mapNote() {
		return "map: declarations only, no content. A plain read (no map) returns the file; start/end reads a line "
			"range, around/from/to" + toolMentions::advice(" (or ft_def)") + " one region";
	}

	// Beside whole files, ranges take all the room but one part in so many.
	constexpr std::size_t RANGE_SHARE = 4;
	// What the paths, notes and delimiters of one read add when several are joined.
	constexpr std::size_t JOINING_BYTES = 100;

	// What one read may say: what the schema lists for an entry of reads, and what it else has from the call.
	// parameters are ft_show's.
	Strings readKeys(const Json& parameters) {
		Strings keys = givenValue::keys(parameters["reads"]["items"]["properties"]);
		givenValue::append(keys, {"base", "hex"});
		return keys;
	}

	std::string wantedPath(const Json& arguments) {
		const Json& file = arguments["file"];
		if(!file.isText() || file.text().empty()) fail("file must be a non-empty path");
		return ftCall::resolvedPath(file, arguments["base"], "file");
	}

	bool isGlob(const std::string& path) {
		return pathGlob::isPattern(path) && !files::exists(path) && !files::isLink(path);
	}

	// The files a glob matches, or the path itself: a glob that matches nothing is refused where it is read.
	Strings filesNamed(const std::string& path) {
		if(!isGlob(path)) return {path};
		Strings found = pathGlob::expand(path);
		std::erase_if(found, files::isFolder);
		if(found.empty()) return {path};
		return found;
	}

	// A read of one glob as the reads of the files it matches.
	Json withGlobInFiles(const Json& arguments) {
		const Json& file = arguments["file"];
		if(!file.isText() || !arguments["files"].isNull() || !pathGlob::isPattern(file.text())) return arguments;
		const std::string path = wantedPath(arguments);
		const Strings found = filesNamed(path);
		if(found.size() == 1 && found[0] == path) return arguments;
		Json read = arguments;
		read.fields().erase("file");
		read["files"] = found;
		return read;
	}

	// file beside files reads the union of both, in the order named, each path once: no argument is dropped
	// because another was given.
	Json withFileInFiles(Json arguments) {
		const Json named = std::as_const(arguments)["files"];
		if(!givenValue::isGroup(named) || named.size() == 0) {
			arguments.fields().erase("files");
			return arguments;
		}
		const Json file = std::as_const(arguments)["file"];
		arguments.fields().erase("file");
		Json::List paths = givenValue::list(named);
		if(file.isText() && !file.text().empty()) {
			std::erase(paths, file);
			paths.insert(paths.begin(), file);
		}
		arguments["files"] = paths;
		return arguments;
	}

	// What files worth comparing share: their name, or for settings their name but for its numbers.
	std::string sharedNameOf(const std::string& path) {
		const std::string name = files::nameOf(path);
		if(!settingsDrift::namesConfig(path)) return name;
		return regex::replace("~\\d+~", "#", name);
	}

	// The numbers in a file's name, without leading zeros.
	Strings numbersIn(const std::string& path) {
		Strings numbers;
		for(const regex::match& found : regex::all("~\\d+~", files::nameOf(path))) {
			numbers.push_back(text::trimLeft(found[0], "0"));
		}
		return numbers;
	}

	// Whether the first of two names alike but for their numbers has the lower one: v9 before v10.
	bool isLowerVersion(const std::string& first, const std::string& second) {
		const auto isLower = [](const std::string& left, const std::string& right) {
			if(left.size() != right.size()) return left.size() < right.size();
			return left < right;
		};
		return std::ranges::lexicographical_compare(numbersIn(first), numbersIn(second), isLower);
	}

	std::string placeIn(const std::string& list, std::size_t index) {
		return list + "[" + std::to_string(index) + "]";
	}

	// The read once for each of the files its entry of the call names, which are told apart when they are several.
	std::vector<labelledRead> readsOfEntry(const labelledRead& entry, const Strings& paths, const std::string& shownBase) {
		std::vector<labelledRead> reads;
		for(const std::string& path : paths) {
			std::string label = entry.label;
			if(paths.size() > 1) label += ": " + shownPath::from(shownBase, path);
			reads.push_back({label, entry.read.with(Json::object({{"file", path}}))});
		}
		return reads;
	}

	// The read of each file that files names, each file once: one named by itself may be matched by a glob too.
	std::vector<labelledRead> wantedReads(const Json& arguments, const Json& read, const std::string& shownBase) {
		std::vector<labelledRead> reads;
		std::unordered_set<std::string> named;
		std::size_t index = 0;
		for(const Json& given : arguments["files"].items()) {
			const std::string label = placeIn("files", index++);
			Strings paths;
			for(const Json& file : givenValue::list(ftCall::separated(given, arguments["base"]))) {
				if(!file.isText() || file.text().empty()) fail(label + " must be a non-empty path");
				givenValue::append(paths, filesNamed(ftCall::resolvedPath(file, arguments["base"], label)));
			}
			for(const labelledRead& wanted : readsOfEntry({label, read}, paths, shownBase)) {
				if(named.insert(wanted.read["file"].text()).second) reads.push_back(wanted);
			}
		}
		return reads;
	}

	// The part of one file the call asked for, or its map. hex is no part of a file: it applies to every read.
	Json rangeIn(const Json& arguments) {
		Json range = Json::object();
		for(const auto& [name, value] : arguments.fields()) {
			if(name == "map" || (name != "hex" && text::isOneOf(name, showTool::SINGLE_FILE_OPTIONS))) range[name] = value;
		}
		return range;
	}

	// The path a read of this file under this base reads, '' for one that cannot be resolved.
	std::string resolvedFile(const Json& file, const Json& given, const Json& call) {
		std::string path;
		Json base = given;
		if(base.isNull()) base = call;
		failureOf([&]() { path = ftCall::resolvedPath(file, base, "file"); });
		return path;
	}

	// What the call names a path beside reads by: "file", or its place in files.
	std::string labelBesideReads(const Json& path, const Json& given) {
		if(path == given["file"]) return "file";
		const Json::List files = givenValue::list(given["files"]);
		const auto found = std::ranges::find(files, path);
		return placeIn("files", static_cast<std::size_t>(found - files.begin()));
	}

	// file or files given beside reads, each as one read with the range the call gave; without one, a file that reads
	// names is read there alone. A range with no file to apply to is refused, since no read would use it.
	std::vector<labelledRead> readsOfFiles(const Json& arguments, const Json& given, const Json::List& listed) {
		const Json range = rangeIn(arguments);
		Json::List paths = arguments["files"].items();
		if(!arguments["file"].isNull()) paths = {arguments["file"]};
		if(paths.empty() && range.size() > 0) {
			fail(text::join(", ", givenValue::keys(range)) + " beside reads applies to no file: give each read its own range");
		}
		const Json& base = arguments["base"];
		if(range.size() == 0) {
			std::erase_if(paths, [&](const Json& path) {
				const std::string named = resolvedFile(path, Json(), base);
				return std::ranges::any_of(listed, [&](const Json& read) {
					return resolvedFile(read["file"], read["base"], base) == named;
				});
			});
		}
		std::vector<labelledRead> reads;
		for(const Json& path : paths) {
			reads.push_back({labelBesideReads(path, given), range.with(Json::object({{"file", path}}))});
		}
		return reads;
	}

	// Each read of a glob as one read a file it matches.
	std::vector<labelledRead> withGlobsRead(const std::vector<labelledRead>& reads, const Json& base,
		const std::string& shownBase) {
		std::vector<labelledRead> expanded;
		for(const labelledRead& entry : reads) {
			const std::string path = resolvedFile(entry.read["file"], entry.read["base"], base);
			if(path.empty() || !isGlob(path)) {
				expanded.push_back(entry);
				continue;
			}
			const std::vector<labelledRead> matched = readsOfEntry(entry, filesNamed(path), shownBase);
			expanded.insert(expanded.end(), matched.begin(), matched.end());
		}
		return expanded;
	}

	// The reads of a call, each labelled by the entry it was given as, whatever is read before it. given are the
	// arguments as they came, before file and files were made one list.
	std::vector<labelledRead> readsIn(const Json& arguments, const Json& given, const std::string& shownBase) {
		Json entries = pastedJson::orDecoded(arguments["reads"]);
		if(!std::as_const(entries)["file"].isNull()) entries = Json::list({entries});
		if(!givenValue::isGroup(entries) || entries.size() == 0) {
			fail("reads must be a non-empty list of {file, start/end | around | from/to | map}");
		}
		const Json::List listed = givenValue::list(entries);
		std::vector<labelledRead> reads = readsOfFiles(arguments, given, listed);
		for(std::size_t index = 0; index < listed.size(); index++) {
			reads.push_back({placeIn("reads", index), listed[index]});
		}
		return withGlobsRead(reads, arguments["base"], shownBase);
	}

	// A misspelled key left out would answer with another part of the file than the one asked for.
	void refuseUnknownKeys(const Json& read, const Json& parameters) {
		const Strings known = readKeys(parameters);
		Strings unknown = givenValue::keys(read);
		std::erase_if(unknown, [&](const std::string& key) { return text::isOneOf(key, known); });
		if(unknown.empty()) return;
		fail("a read takes no " + text::join(", ", unknown) + "; it takes " + text::join(", ", known));
	}

	// One entry of reads as the arguments of a single read, with the call's base, clip and hex unless it names its own.
	Json readArguments(Json read, const Json& arguments, const Json& parameters, const std::string& label) {
		const Json& given = read;
		const bool isOne = givenValue::isGroup(given) && given["reads"].isNull() && given["files"].isNull();
		if(!isOne) fail(label + " must be one {file, ...} read");
		refuseUnknownKeys(given, parameters);
		const std::string problem = schemaTypes::readScalars(read, parameters);
		if(!problem.empty()) fail(problem);
		for(const char* shared : {"base", "clip", "hex"}) {
			if(given[shared].isNull() && !arguments[shared].isNull()) read[shared] = arguments[shared];
		}
		return read;
	}

	// The files the reads name, resolved; a read whose path cannot be resolved reports itself when it runs.
	Strings filesOfReads(const std::vector<labelledRead>& reads, const Json& arguments, const Json& parameters) {
		Strings paths;
		for(const auto& [label, read] : reads) {
			failureOf([&]() { paths.push_back(wantedPath(readArguments(read, arguments, parameters, label))); });
		}
		return paths;
	}

	[[noreturn]] void refuseGlob(const std::string& path) {
		caseMisses misses;
		pathGlob::expandNoting(path, misses);
		fail("only folders match " + path + toolMentions::advice("; ft_ls lists them"));
	}

	// around, from and to are patterns; a line number given as one would be left out, and the whole file read.
	void addPattern(Strings& command, const std::string& name, const Json& arguments) {
		const Json& value = arguments[name];
		if(value.isNull()) return;
		if(!value.isText()) {
			fail(name + " is a PCRE, not " + value.plain() + "; lines are read by number with start and end");
		}
		if(!value.text().empty()) givenValue::append(command, {"--" + name, value.text()});
	}

	void addNumber(Strings& command, const std::string& flag, const Json& value) {
		if(!value.isNull()) givenValue::append(command, {flag, std::to_string(value.integer())});
	}

	void addPaths(Strings& command, const std::string& flag, const Strings& paths) {
		if(!paths.empty()) givenValue::append(command, {flag, text::join("\n", paths)});
	}

	// What a log and its rotations have in common: their folder and the start of their names.
	std::string logOf(const std::string& path) {
		const std::string name = files::nameOf(path);
		return files::folderOf(path) + "/" + name.substr(0, name.find_first_of(".-"));
	}

	// "12 reads, 3 could not be read"
	std::string countOf(std::size_t reads, std::size_t failed) {
		std::string count = std::to_string(reads) + " reads";
		if(failed > 0) count += ", " + std::to_string(failed) + " could not be read";
		return count;
	}

	// Whether a note is about the log a file belongs to and its rotations (rotatedSiblings::shownWords() and
	// earliestErrorWords()), and so says the same of each file of that log.
	bool isAboutLog(const std::string& note) {
		return regex::matches("~^oldest first: .*; the earliest ERROR in these \\d+ files is "
			"|^.* also holds .*, older rotations of .* not shown; ~", note);
	}

	// The reads with each note that an earlier one gives too led by its file, as it will be shown: replyBudget counts
	// notes in the same words once.
	std::vector<ftResult> withNotesToldApart(std::vector<ftResult> parts) {
		const std::string mapped = mapNote();
		std::unordered_set<std::string> said;
		for(ftResult& part : parts) {
			for(std::string& note : part.notes) {
				if(said.insert(note).second || note == mapped || isAboutLog(note)) continue;
				note = part.source + ": " + note;
			}
		}
		return parts;
	}

	// Several reads as one result under the verdict.
	ftResult joinedReads(const std::string& verdict, std::vector<ftResult> parts, const std::string& delimiter) {
		// The map advisory is about the kind of read, not about a file, so it is said once, last; a note on the log that
		// two reads belong to is said once, with the first read. Any other is about one file and is said of each, as a
		// file without it would look free of what the note tells.
		const std::string mapped = mapNote();
		bool isMapped = false;
		std::unordered_set<std::string> said;
		for(ftResult& part : parts) {
			isMapped = isMapped || text::isOneOf(mapped, part.notes);
			std::erase_if(part.notes, [&](const std::string& note) {
				return note == mapped || (said.contains(note) && isAboutLog(note));
			});
			said.insert(part.notes.begin(), part.notes.end());
		}
		ftResult joined = ftResult::joined(verdict, parts, delimiter);
		if(isMapped) joined.notes.push_back(mapped);
		return joined;
	}

	// The first count reads, shortened to fit together: those of a range, which was asked for, may take most of the
	// room, and whole files share what they leave.
	std::vector<ftResult> fittedReads(const std::vector<ftResult>& parts, const std::vector<bool>& areWhole,
		std::size_t count, std::size_t bytes) {
		std::vector<ftResult> ranges;
		std::vector<ftResult> whole;
		for(std::size_t index = 0; index < count; index++) {
			if(areWhole[index]) {
				whole.push_back(parts[index]);
			} else {
				ranges.push_back(parts[index]);
			}
		}
		std::size_t rangeBytes = bytes;
		if(!whole.empty()) rangeBytes = bytes / RANGE_SHARE * (RANGE_SHARE - 1);
		ranges = replyBudget::fittedTogether(std::move(ranges), rangeBytes);
		std::size_t taken = 0;
		for(const ftResult& range : ranges) taken += range.text().size();
		whole = replyBudget::fittedTogether(std::move(whole), bytes - std::min(bytes, taken));
		std::vector<ftResult> fitted;
		auto nextRange = ranges.begin();
		auto nextWhole = whole.begin();
		for(std::size_t index = 0; index < count; index++) {
			if(areWhole[index]) {
				fitted.push_back(*nextWhole++);
			} else {
				fitted.push_back(*nextRange++);
			}
		}
		return fitted;
	}
}

bool showTool::isWholeRead(const Json& read) {
	return std::ranges::none_of(SINGLE_FILE_OPTIONS, [&](const std::string& option) { return !read[option].isNull(); });
}

void shownConfigs::remember(const std::string& path) {
	if(!settingsDrift::namesConfig(path) || std::ranges::find(paths, path) != paths.end()) return;
	paths.push_back(path);
	if(paths.size() > KEPT) paths.pop_front();
}

Strings shownConfigs::sameNamed(const std::string& path) const {
	const std::string name = files::nameOf(path);
	Strings found;
	for(const std::string& shown : paths) {
		if(shown != path && files::nameOf(shown) == name) found.push_back(shown);
	}
	return found;
}

std::string shownConfigs::otherVersionOf(const std::string& path) const {
	const auto isOther = [&](const std::string& shown) {
		return files::folderOf(shown) == files::folderOf(path) && files::nameOf(shown) != files::nameOf(path)
			&& sharedNameOf(shown) == sharedNameOf(path);
	};
	const auto found = std::find_if(paths.rbegin(), paths.rend(), isOther);
	if(found == paths.rend()) return "";
	return *found;
}

ftResult showTool::run(const Json& given) {
	oneCall call;
	call.shownBase = ftCall::shownBase(given["base"]);
	Json arguments = withFileInFiles(given);
	if(!arguments["reads"].isNull()) return readReads(call, arguments, given);
	arguments = withGlobInFiles(arguments);
	if(!arguments["files"].isNull()) return readFiles(call, arguments);
	return readOne(call, arguments);
}

void showTool::oneCall::take(const Strings& paths) {
	files = paths;
	logs.clear();
	for(const std::string& path : paths) logs[logOf(path)].push_back(path);
}

// A range, block or span given beside files applies to each file, as head -n 5 a b does.
ftResult showTool::readFiles(oneCall& call, const Json& arguments) {
	Json one = Json::object();
	for(const std::string& key : readKeys(parameters)) {
		if(!arguments[key].isNull()) one[key] = arguments[key];
	}
	const std::vector<labelledRead> reads = wantedReads(arguments, one, call.shownBase);
	Strings paths;
	for(const labelledRead& wanted : reads) paths.push_back(wanted.read["file"].text());
	call.take(paths);
	return readEach(call, reads, arguments, "\n\n");
}

ftResult showTool::readReads(oneCall& call, const Json& arguments, const Json& given) {
	const std::vector<labelledRead> reads = readsIn(arguments, given, call.shownBase);
	call.take(filesOfReads(reads, arguments, parameters));
	return readEach(call, reads, arguments, std::string("\n") + READ_DELIMITER + "\n");
}

// A read that fails (a file missing or binary) reports in its place and the others still print; the call
// fails only when every read does.
ftResult showTool::readEach(const oneCall& call, const std::vector<labelledRead>& reads, const Json& arguments,
	const std::string& delimiter) {
	std::vector<ftResult> parts;
	std::vector<bool> areWhole;
	Strings failures;
	for(const labelledRead& entry : reads) {
		const std::string& label = entry.label;
		ftResult part;
		const std::optional<ftError> failure = failureOf([&]() {
			part = readOne(call, readArguments(entry.read, arguments, parameters, label));
		});
		if(failure) {
			failures.push_back(label + ": " + failure->message);
			part.verdict = failures.back();
		}
		parts.push_back(part);
		areWhole.push_back(isWholeRead(entry.read));
	}
	if(failures.size() == parts.size()) fail(text::join("\n", failures));
	const Strings sameNamed = call.sameNamedNotes();
	if(parts.size() == 1) {
		givenValue::append(parts[0].notes, sameNamed);
		return parts[0];
	}
	const std::string verdict = countOf(parts.size(), failures.size());
	ftResult result = joinedReads(verdict, parts, delimiter);
	givenValue::append(result.notes, sameNamed);
	result.within = [parts, areWhole, sameNamed, delimiter, verdict](std::size_t bytes) {
		const std::size_t room = bytes - std::min(bytes, text::join("\n", sameNamed).size());
		const std::size_t count = replyBudget::countFitting(withNotesToldApart(parts), room, JOINING_BYTES);
		const std::size_t left = room - std::min(room, count * JOINING_BYTES);
		ftResult shorter = joinedReads(verdict, fittedReads(parts, areWhole, count, left), delimiter);
		givenValue::append(shorter.notes, sameNamed);
		if(count < parts.size()) shorter.notes.push_back(replyBudget::cutNote(count, parts.size(), "reads"));
		return shorter;
	};
	return result;
}

// One read of one file: its map, a range, a block or a span, a hex dump, or the whole file.
ftResult showTool::readOne(const oneCall& call, const Json& arguments) {
	const std::string path = wantedPath(arguments);
	ftResult result;
	if(arguments["map"].truthy()) {
		result = mapOf(call, path);
	} else {
		if(isGlob(path)) refuseGlob(path);
		result = readPart(call, readCommand(call, arguments, path));
		result.source = call.shownPathOf(path);
		noteOtherVersion(call, result, path);
		result.within = [read = shortenedRead(call.shownBase, path, arguments, result)](std::size_t bytes) {
			return read.within(bytes);
		};
	}
	result.source = call.shownPathOf(path);
	return result;
}

// One file's map: the outline's verdict, the facts ft show prints above a read (line endings, line count, indent
// regions), then the declarations with their line numbers, and the first time a note naming how to get the content. Its
// data is the outline's.
ftResult showTool::mapOf(const oneCall& call, const std::string& path) {
	const std::string facts = readPart(call, {"show", "--facts", path, "1", "1"}).body;
	ftResult outline = ftCall::recorded(call.shownBase, {"outline", path});
	ftCall::requireAnswer(outline);
	if(outline.noResult) {
		const std::string sentence = outline.verdict;
		outline = ftResult();
		outline.verdict = sentence;
	}
	outline.body = facts.substr(0, facts.find("\n\n")) + "\n" + outline.body;
	const std::lock_guard<std::mutex> lock(guard);
	if(!isMapNoteGiven) outline.notes.push_back(mapNote());
	isMapNoteGiven = true;
	return outline;
}

ftResult showTool::readPart(const oneCall& call, const Strings& command) const {
	ftResult result = ftCall::recorded(call.shownBase, command);
	ftCall::nameParameters(result, parameters);
	ftCall::requireAnswer(result);
	return result;
}

Strings showTool::readCommand(const oneCall& call, const Json& arguments, const std::string& path) {
	Strings command = {"show"};
	for(const char* pattern : {"around", "from", "to"}) addPattern(command, pattern, arguments);
	addNumber(command, "--last", arguments["last"]);
	if(!arguments["bytes"].text().empty()) givenValue::append(command, {"--bytes", arguments["bytes"].text()});
	if(arguments["hex"].truthy()) command.push_back("--hex");
	addNumber(command, "--clip", arguments["clip"]);
	const auto log = call.logs.find(logOf(path));
	if(log != call.logs.end()) {
		Strings others = log->second;
		std::erase(others, path);
		addPaths(command, "--listed", others);
	}
	addPaths(command, "--shown", configsNamedLike(path));
	command.push_back(path);
	// ft reads a lone number as the START line, so end with no start reads from line 1, as head -n does.
	const Json& start = arguments["start"];
	const Json& end = arguments["end"];
	if(!start.isNull() || !end.isNull()) command.push_back(std::to_string(givenValue::integer(arguments, "start", 1)));
	if(!end.isNull()) command.push_back(std::to_string(end.integer()));
	return command;
}

Strings showTool::configsNamedLike(const std::string& path) {
	const std::lock_guard<std::mutex> lock(guard);
	return configs.sameNamed(path);
}

// Files of one name read in one call get a note naming the ft_diff call that compares two of them, because
// comparing them by eye mistakes a change of layout or key order for a change of settings. So do two versions of one
// settings file: Haiku 5.5 read pricing.v1.json and pricing.v2.json together and missed the key only one of them has.
// Those are compared from the lower number to the higher, so that a change reads as it happened.
Strings showTool::oneCall::sameNamedNotes() const {
	if(toolMentions::isHidden("diff")) return {};
	Strings notes;
	orderedMap<std::string, Strings> byName;
	for(const std::string& path : givenValue::distinct(files)) byName[sharedNameOf(path)].push_back(path);
	for(const auto& [shared, paths] : byName) {
		if(paths.size() < 2) continue;
		std::string named = "named " + ::files::nameOf(paths[0]);
		if(::files::nameOf(paths[0]) != ::files::nameOf(paths[1])) named = "named alike but for a number";
		std::string how = "line by line";
		if(settingsDrift::namesConfig(paths[0])) how = "key by key";
		notes.push_back(std::to_string(paths.size()) + " files " + named + "; " + diffCall(paths[1], paths[0])
			+ " compares two of them " + how + ", not by eye");
	}
	return notes;
}

void showTool::noteOtherVersion(const oneCall& call, ftResult& result, const std::string& path) {
	if(!settingsDrift::namesConfig(path)) return;
	const std::string other = otherVersionToNote(call, path);
	if(other.empty() || toolMentions::isHidden("diff")) return;
	result.notes.push_back(call.shownPathOf(other) + ", read before, is named alike but for a number; "
		+ call.diffCall(path, other) + " compares the two key by key, not by eye");
}

// It looks and remembers in one step, so of two versions read by two calls at once the later one sees the other.
std::string showTool::otherVersionToNote(const oneCall& call, const std::string& path) {
	const std::lock_guard<std::mutex> lock(guard);
	const std::string other = configs.otherVersionOf(path);
	configs.remember(path);
	// Files of one call are told of together, by sameNamedNotes().
	if(other.empty() || text::isOneOf(other, call.files) || !versionsNoted.insert({other, path}).second) return "";
	return other;
}

// Of two versions the lower is the one compared against.
std::string showTool::oneCall::diffCall(std::string file, std::string against) const {
	if(::files::nameOf(file) != ::files::nameOf(against) && isLowerVersion(against, file)) std::swap(file, against);
	return "ft_diff file=" + shownPathOf(file) + " against=" + shownPathOf(against);
}

std::string showTool::oneCall::shownPathOf(const std::string& path) const {
	return shownPath::from(shownBase, path);
}
