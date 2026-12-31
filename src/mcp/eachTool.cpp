#include "stepTools.h"

#include "cappedRun.h"
#include "caseMisses.h"
#include "exitStatus.h"
#include "fail.h"
#include "files.h"
#include "givenPath.h"
#include "givenValue.h"
#include "pathGlob.h"
#include "regex.h"
#include "shellWords.h"
#include "shownPath.h"
#include "stepInput.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>
#include <functional>
#include <ranges>

namespace {
	constexpr long long DEFAULT_MAX_ITEMS = 100;
	// With the character before it when that belongs to the same path or word.
	const std::string PLACEHOLDER = "~([\\w./-]?)\\{(item|file|basename|stem|ext|dir)\\}~";
	const std::string ITEM = "{item}";
	// The item as find -exec and xargs write it.
	const std::string BARE_ITEM = "{}";
	// The arguments whose own braces may mean something else.
	const Strings CODE_ARGUMENTS = {"code", "stdin"};
	const std::string EXEC = "exec";
	const std::string COMMAND = "command";
	// A word of a command line with its quotes and backslashes still on.
	const std::string QUOTED_WORD = R"re(~(?:[^\s'"\\]|\\.|'[^']*+'|"(?:[^"\\]|\\.)*+")++~s)re";
	// How many failures get their whole output, and how many lines of it.
	constexpr std::size_t FAILURES_SHOWN = 5;
	constexpr std::size_t FAILURE_LINES = 30;
	// The widest an item column grows; a longer item pushes its own row out instead.
	constexpr std::size_t ITEM_WIDTH = 40;

	struct itemRun {
		std::string item;
		std::string tool;
		ftResult result;
		// The start of a failure's output, '' when its row holds all of it.
		std::string excerpt = "";

		bool hasFailed() const { return toolStep::statusOf(tool, result) == toolStep::status::failed; }
	};

	struct itemSource {
		Strings items;
		// Where they came from, for an answer that has none.
		std::string words;
		// Whether they were given as files, so that one that does not exist is still meant as one.
		bool areFiles = false;
	};

	// The step filled in for each item, and what the reply says of how.
	struct filledSteps {
		Json::List calls;
		std::string note;
	};

	Strings filesOnly(const Strings& paths) {
		Strings kept;
		std::ranges::copy_if(paths, std::back_inserter(kept), files::isFile);
		return kept;
	}

	// Each path, or the files its glob matches, once each and relative to base when under it, as the step's own
	// paths resolve against base. A path that names no file stays, so its row says so. misses keeps the files a glob
	// passed over only for their letter case.
	Strings filesNamed(const Strings& patterns, const std::string& base, caseMisses& misses) {
		Strings named;
		for(const std::string& pattern : patterns) {
			const std::string path = givenPath::under(base, pattern);
			if(!text::startsWith(path, "/")) fail("files: " + path + " is relative, so it needs base");
			if(files::exists(path) || !pathGlob::isPattern(path)) {
				named.push_back(shownPath::from(base, path));
				continue;
			}
			const Strings found = filesOnly(pathGlob::expand(path));
			for(const std::string& missed : filesOnly(pathGlob::passedOverByCase(path, found))) {
				misses.add(shownPath::from(base, missed), {pattern});
			}
			for(const std::string& file : found) named.push_back(shownPath::from(base, file));
		}
		return givenValue::distinct(named);
	}

	itemSource itemsIn(const Json& arguments, const std::string& base, caseMisses& misses) {
		Strings given;
		for(const char* source : {"items", "files", "stdin"}) {
			const Json& value = arguments[source];
			if(!value.isNull() && value != Json("") && !(givenValue::isGroup(value) && value.size() == 0)) {
				given.push_back(source);
			}
		}
		// What a step before it printed was nothing.
		if(given.empty() && arguments["stdin"] == Json("")) return {{}, "stdin"};
		if(given.size() != 1) {
			fail("give one of items (a list), files (paths or globs) or stdin (one item per line), not "
				+ std::to_string(given.size()));
		}
		if(given[0] == "items") return {givenValue::texts(arguments, "items"), "items"};
		if(given[0] == "stdin") {
			const std::string lines = text::replace("\r\n", "\n", stepInput::textOf(arguments));
			return {textLines::filled(textLines::of(lines)), "stdin"};
		}
		const Strings patterns = givenValue::texts(arguments, "files");
		return {filesNamed(patterns, base, misses), "files " + text::join(" ", patterns), true};
	}

	// {item}, or {file}, is the item whole; the rest read it as a path: src/a.txt has basename a.txt, stem a, ext txt and
	// dir src.
	std::string partOf(const std::string& item, const std::string& part) {
		if(part == "basename") return files::nameOf(item);
		if(part == "stem") return files::stemOf(item);
		if(part == "ext") return files::extensionOf(item);
		if(part == "dir") return files::folderOf(item);
		return item;
	}

	// located is the item as the step finds it. It goes in where a path begins; after a folder, as in copies/{item}, the
	// item goes in as it was given.
	std::string filledText(const std::string& pattern, const std::string& item, const std::string& located) {
		return regex::replaceEach(PLACEHOLDER, [&](const regex::match& found) {
			if(found[1].empty()) return partOf(located, found[2]);
			return found[1] + partOf(item, found[2]);
		}, pattern);
	}

	// The value with every text in it changed.
	Json withTexts(Json value, const std::function<std::string(const std::string&)>& changed) {
		std::vector<Json*> pending = {&value};
		while(!pending.empty()) {
			Json& part = *pending.back();
			pending.pop_back();
			if(part.isText()) {
				part = changed(part.text());
			} else if(part.isList()) {
				for(Json& inner : part.items()) pending.push_back(&inner);
			} else if(part.isObject()) {
				for(auto& [name, inner] : part.fields()) pending.push_back(&inner);
			}
		}
		return value;
	}

	// The folder the step's paths resolve against for an item: base, or a base of its own.
	std::string folderOf(const Json& step, const std::string& item, const std::string& base) {
		Json own = Json::object();
		if(step["base"].isText()) own["base"] = filledText(step["base"].text(), item, item);
		givenValue::lendBase(own, Json::object({{"base", base}}));
		return givenValue::base(own);
	}

	// A path relative to base as a step finds it whose own paths resolve against folder.
	std::string locatedIn(const std::string& folder, const std::string& path, const std::string& base) {
		if(folder == base) return path;
		return givenPath::under(base, path);
	}

	std::string anyItemNamed(const std::string& given) {
		return text::replace(BARE_ITEM, ITEM, given);
	}

	// A word that holds a blank is code, such as python's "d = {}; ...".
	std::string itemNamedInWord(const std::string& word) {
		if(word.find_first_of(text::whitespace) != text::npos) return word;
		return anyItemNamed(word);
	}

	std::string itemNamedInLine(const std::string& line) {
		return regex::replaceEach(QUOTED_WORD, [](const regex::match& found) { return itemNamedInWord(found[0]); }, line);
	}

	// The step with {} read as {item}, when it names no placeholder.
	Json withItemNamed(Json step) {
		if(regex::matches(PLACEHOLDER, step.plain())) return step;
		const bool isExec = std::as_const(step)["tool"] == Json(EXEC);
		for(auto& [name, value] : step.fields()) {
			if(text::isOneOf(name, CODE_ARGUMENTS)) continue;
			if(isExec && name == COMMAND && givenValue::list(value).size() == 1) {
				value = withTexts(value, itemNamedInLine);
			} else if(isExec && (name == COMMAND || name == "args")) {
				value = withTexts(value, itemNamedInWord);
			} else {
				value = withTexts(value, anyItemNamed);
			}
		}
		return step;
	}

	// An exec step whose command is one text, as the list of its words, so that the name of a file stays one word
	// whatever is in it. The step as it is where ft_exec does not split the command, or refuses it.
	Json withWordsApart(const Json& step, const std::string& item, const std::string& folder) {
		if(step["tool"] != Json(EXEC)) return step;
		const Strings command = givenValue::texts(step[COMMAND]);
		if(command.size() != 1 || !regex::matches(PLACEHOLDER, command[0])) return step;
		const shellWords line = shellWords::of(command[0]);
		if(line.words.size() < 2 || !line.isPlain() || !line.expandedIn(folder).empty()) return step;
		const auto takesItem = [](const std::string& pattern) { return regex::matches(PLACEHOLDER, pattern); };
		if(std::ranges::any_of(line.patterns, takesItem)) return step;
		const std::string program = text::trim(filledText(command[0], item, item));
		if(files::isFile(givenPath::under(folder, program))) return step;
		Json apart = step;
		apart[COMMAND] = line.words;
		return apart;
	}

	Json filled(const Json& step, const std::string& item, const itemSource& source, const std::string& base) {
		const std::string folder = folderOf(step, item, base);
		std::string located = item;
		if(source.areFiles) located = locatedIn(folder, item, base);
		Json pattern = step;
		if(source.areFiles || (!item.empty() && files::exists(givenPath::under(folder, item)))) {
			pattern = withWordsApart(step, item, folder);
		}
		return withTexts(pattern, [&](const std::string& given) { return filledText(given, item, located); });
	}

	// The files an item names: itself, or each word of "x.js data/a.json"; none when it is anything else.
	Strings filesIn(const std::string& item, const std::string& base) {
		if(files::isFile(givenPath::under(base, item))) return {item};
		const shellWords line = shellWords::of(item);
		const auto isThere = [&](const std::string& word) { return files::isFile(givenPath::under(base, word)); };
		if(!line.isPlain() || !std::ranges::all_of(line.words, isThere)) return {};
		return line.words;
	}

	Json withLastArguments(Json step, const Strings& words) {
		Json::List arguments = givenValue::list(std::as_const(step)["args"]);
		for(const std::string& word : words) arguments.push_back(word);
		step["args"] = arguments;
		return step;
	}

	// A step that names no {item}: a program takes each file as its last argument, as xargs gives it; any other step is
	// the same each time, which is what a count of runs asks for.
	filledSteps unnamedSteps(const Json& step, const itemSource& source, const std::string& base) {
		const std::string tool = step["tool"].text();
		filledSteps filled;
		if(tool == "run" || tool == EXEC) {
			const std::string folder = folderOf(step, "", base);
			for(const std::string& item : source.items) {
				Strings named = {item};
				if(!source.areFiles) named = filesIn(item, base);
				for(std::string& path : named) {
					const bool isInFolder = !source.areFiles && files::isFile(givenPath::under(folder, path));
					if(!isInFolder) path = locatedIn(folder, path, base);
				}
				if(!named.empty()) filled.calls.push_back(withLastArguments(step, named));
			}
			filled.note = "the step names no {item}, so each file went in as its last argument";
		}
		if(filled.calls.size() == source.items.size()) return filled;
		if(!filled.calls.empty()) {
			fail("step names no {item}, and only some items are files: put {item} (or {basename}, {stem}, {ext}, {dir}) "
				"where each item goes");
		}
		filled.calls.assign(source.items.size(), step);
		filled.note = "the step names no {item}, so it ran the same for each item"
			+ toolMentions::advice("; until it works: ft_retry");
		return filled;
	}

	filledSteps stepsFor(const Json& step, const itemSource& source, const std::string& base) {
		if(!regex::matches(PLACEHOLDER, step.plain())) return unnamedSteps(step, source, base);
		filledSteps steps;
		for(const std::string& item : source.items) steps.calls.push_back(filled(step, item, source, base));
		return steps;
	}

	// Every text in the step's arguments in their order, its tool name and code aside.
	Strings textsOf(const Json& step) {
		Strings texts;
		std::vector<const Json*> pending = {&step};
		while(!pending.empty()) {
			const Json& part = *pending.back();
			pending.pop_back();
			if(part.isText()) texts.push_back(part.text());
			for(const Json& inner : part.items() | std::views::reverse) pending.push_back(&inner);
			for(const auto& [name, inner] : part.fields() | std::views::reverse) {
				if(name != "tool" && !text::isOneOf(name, CODE_ARGUMENTS)) pending.push_back(&inner);
			}
		}
		return texts;
	}

	// All that a call printed, also what its body leaves out.
	std::string wholeOutput(const itemRun& run) {
		return text::trim(toolStep::outputOf(run.tool, cappedRun::whole(run.result)));
	}

	// The start of a failure's output for the section below the rows, '' when its row holds all of it.
	std::string excerptOf(const itemRun& run, const std::string& output) {
		if(!text::contains(output, "\n") && output.size() <= toolStep::LINE_CLIP) return "";
		return toolStep::excerpt(text::trim(toolStep::outputOf(run.tool, run.result)), FAILURE_LINES, output);
	}

	std::string withItemOut(const std::string& given, const std::string& item) {
		if(item.empty()) return given;
		return text::replace(item, ITEM, given);
	}

	// Whether every item failed with one ending and one output, as it stands or with the item in it written {item}. Of the
	// outputs, which may be long, it keeps the first only.
	class failuresCompared {
	public:
		void add(const itemRun& run, const std::string& output) {
			if(!run.hasFailed()) {
				areEqual = false;
				areEqualButForItem = false;
			}
			if(!areAlike()) return;
			const std::string ending = toolStep::statusWord(run.tool, run.result) + "\n";
			const std::string withoutItem = ending + withItemOut(output, run.item);
			if(count == 0) {
				first = ending + output;
				firstWithoutItem = withoutItem;
			}
			count++;
			if(first != ending + output) areEqual = false;
			if(firstWithoutItem != withoutItem) areEqualButForItem = false;
		}

		// The line every item gave; '' unless at least two items ran and all failed alike. It is cut only once the items
		// are out of it, and only when the output is shown below it.
		std::string sharedLine(const std::vector<itemRun>& runs) const {
			if(count < 2 || !areAlike()) return "";
			const itemRun& run = runs[0];
			std::string line = toolStep::wholeLine(run.tool, run.result);
			if(!areEqual) line = withItemOut(line, run.item);
			const std::string stopped = toolStep::timeoutWords(run.tool, run.result);
			if(!stopped.empty()) line = stopped + ": " + line;
			if(run.excerpt.empty()) return line;
			return utf8Text::clipped(line, toolStep::LINE_CLIP);
		}

	private:
		long long count = 0;
		bool areEqual = true;
		bool areEqualButForItem = true;
		std::string first;
		std::string firstWithoutItem;

		bool areAlike() const { return areEqual || areEqualButForItem; }
	};

	// One path that ends in the item: no command line, option or assignment.
	bool isPathToItem(const std::string& pattern) {
		if(!text::endsWith(pattern, "/" + ITEM) || text::startsWith(pattern, "-")) return false;
		return pattern.find_first_of(" \t\r\n\"'=") == text::npos;
	}

	// "d/{item} names d/d/a.json, which does not exist, while {item} itself (d/a.json) does ..." when the step
	// puts a folder before {item} that the item already holds, as files=["d/*.json"] items do; '' when no filled path is
	// missing that way.
	std::string doubledFolder(const Json& step, const std::string& item, const std::string& base) {
		if(!files::exists(givenPath::under(base, item))) return "";
		const std::string folder = folderOf(step, item, base);
		for(const std::string& pattern : textsOf(step)) {
			if(!isPathToItem(pattern)) continue;
			const std::string path = filledText(pattern, item, item);
			if(files::exists(givenPath::under(folder, path))) continue;
			return pattern + " names " + path + ", which does not exist, while {item} itself (" + item + ") does: "
				"with files, {item} holds the path with its folder; use {item}, or " + text::replace(ITEM, "{basename}", pattern);
		}
		return "";
	}

	// git names its own exit codes in its verdict.
	std::string endingOf(const itemRun& run) {
		if(run.tool == "git" && !run.result.verdict.empty()) return run.result.verdict;
		const std::string stopped = toolStep::timeoutWords(run.tool, run.result);
		if(!stopped.empty()) return stopped;
		return exitStatus::described(run.result.exit);
	}

	// The output of each failure whose row could not hold it, up to FAILURES_SHOWN of them.
	Strings failureSections(const std::vector<itemRun>& runs) {
		Strings sections;
		long long unshown = 0;
		for(const itemRun& run : runs) {
			if(run.excerpt.empty()) continue;
			if(sections.size() == FAILURES_SHOWN) {
				unshown++;
				continue;
			}
			sections.push_back("---- " + run.item + ": " + endingOf(run) + "\n" + run.excerpt);
		}
		if(unshown > 0) {
			sections.push_back("---- " + quantity::of(unshown, "more failure", "more failures") + " shown by their rows only");
		}
		return sections;
	}

	// One row for a failure the same for every item, with why when the cause is visible, then the first item's
	// output: N copies of one error say nothing the first does not.
	std::string sharedFailureBody(const std::vector<itemRun>& runs, const std::string& shared, const std::string& cause) {
		const std::string count = std::to_string(runs.size());
		Strings lines = {"all " + count + " items  failed  same for all " + count + " items: " + shared};
		if(!cause.empty()) lines[0] += "; " + cause;
		givenValue::append(lines, failureSections({runs[0]}));
		return text::join("\n", lines);
	}

	std::string rerunWords(const ftResult& result) {
		if(result.sessionRun < 2) return "";
		return " (run " + std::to_string(result.sessionRun) + " in this session)";
	}

	// "src/b.txt  nothing  no matches": the item, how its call went, and its first line.
	Strings rowsOf(const std::vector<itemRun>& runs) {
		std::size_t itemWidth = 0;
		std::size_t statusWidth = 0;
		for(const itemRun& run : runs) {
			itemWidth = std::max(itemWidth, std::min(ITEM_WIDTH, run.item.size()));
			statusWidth = std::max(statusWidth, toolStep::statusWord(run.tool, run.result).size());
		}
		Strings rows;
		for(const itemRun& run : runs) {
			const std::string status = text::padRight(toolStep::statusWord(run.tool, run.result), statusWidth);
			rows.push_back(text::padRight(run.item, itemWidth) + "  " + status + "  "
				+ toolStep::oneLine(run.tool, run.result) + rerunWords(run.result));
		}
		return rows;
	}

	// "3 items: 1 ok, 1 failed, 0 found nothing; stopped at the first failure; 1 item not run".
	std::string summaryOf(const std::vector<itemRun>& runs, long long itemCount, long long maxItems) {
		const auto counted = [&](toolStep::status wanted) {
			const auto isWanted = [&](const itemRun& run) { return toolStep::statusOf(run.tool, run.result) == wanted; };
			return std::to_string(std::ranges::count_if(runs, isWanted));
		};
		const long long ran = static_cast<long long>(runs.size());
		std::string summary = quantity::of(ran, "item", "items") + ": " + counted(toolStep::status::ok) + " ok, "
			+ counted(toolStep::status::failed) + " failed, " + counted(toolStep::status::nothing) + " found nothing";
		const long long planned = std::min(itemCount, maxItems);
		if(ran < planned) {
			summary += "; stopped at the first failure; " + quantity::of(planned - ran, "item", "items") + " not run";
		}
		if(itemCount > maxItems) {
			summary += "; max_items " + std::to_string(maxItems) + ": "
				+ quantity::of(itemCount - maxItems, "more item", "more items") + " not run";
		}
		return summary;
	}

	// Cuts what a program printed to the bytes left, at the end of a line, and takes it off them. All the items together
	// may keep what one run may.
	void keepWithin(std::size_t& left, itemRun& run) {
		if(!toolStep::runsProgram(run.tool)) return;
		std::string& data = run.result.data;
		if(data.size() > left) {
			const std::size_t kept = data.substr(0, left).rfind('\n') + 1;
			run.result.lostBytes += static_cast<long long>(data.size() - kept);
			data = data.substr(0, kept);
		}
		left -= data.size();
	}

	long long lostBytesOf(const std::vector<itemRun>& runs) {
		long long lost = 0;
		for(const itemRun& run : runs) lost += run.result.lostBytes;
		return lost;
	}

	// A program keeps no list of the files it names, so they are read out of its text; a filter that kept nothing of it
	// leaves an empty list.
	bool keepsNoList(const itemRun& run) {
		return toolStep::runsProgram(run.tool) && !run.result.files;
	}

	ftResult gathered(const std::vector<itemRun>& runs) {
		ftResult result;
		Strings lines = rowsOf(runs);
		givenValue::append(lines, failureSections(runs));
		result.body = text::join("\n", lines);
		Strings named;
		for(const itemRun& run : runs) {
			const std::string data = text::trimRight(run.result.data, "\n");
			if(!data.empty()) result.data += data + "\n";
			givenValue::append(named, run.result.files.value_or(Strings()));
		}
		if(std::ranges::none_of(runs, keepsNoList)) result.files = givenValue::distinct(named);
		return result;
	}
}

ftResult eachTool::run(const Json& arguments) const {
	const std::string base = givenValue::base(arguments);
	const Json checked = withItemNamed(step.checked("step", arguments["step"]));
	caseMisses misses;
	itemSource source = itemsIn(arguments, base, misses);
	const std::string selector = pathGlob::caseSelector(misses);
	if(source.items.empty()) {
		return ftResult::nothing("0 items: " + source.words + misses.clause(selector)
			+ " named nothing, so the step never ran");
	}
	const long long itemCount = static_cast<long long>(source.items.size());
	const long long maxItems = std::max(1LL, givenValue::integer(arguments, "max_items", DEFAULT_MAX_ITEMS));
	const bool stopsOnFailure = arguments["stop_on_failure"].truthy();
	if(itemCount > maxItems) source.items.resize(static_cast<std::size_t>(maxItems));
	const filledSteps steps = stepsFor(checked, source, base);
	std::vector<itemRun> runs;
	failuresCompared compared;
	std::size_t left = cappedRun::KEPT_LIMIT;
	for(const Json& call : steps.calls) {
		itemRun run = {source.items[runs.size()], checked["tool"].text(), step.outcome(call, base)};
		std::string output;
		if(run.hasFailed()) output = wholeOutput(run);
		run.excerpt = excerptOf(run, output);
		compared.add(run, output);
		keepWithin(left, run);
		runs.push_back(std::move(run));
		if(stopsOnFailure && runs.back().hasFailed()) break;
	}
	ftResult result = gathered(runs);
	result.verdict = summaryOf(runs, itemCount, maxItems);
	const std::string shared = compared.sharedLine(runs);
	if(!shared.empty()) result.body = sharedFailureBody(runs, shared, doubledFolder(checked, runs[0].item, base));
	result.notes = step.notesOn(checked);
	if(!steps.note.empty()) result.notes.push_back(steps.note);
	const long long lost = lostBytesOf(runs);
	if(lost > 0) result.notes.push_back(cappedRun::lostWords(lost));
	const std::string missedWords = misses.words(selector);
	if(!missedWords.empty()) result.notes.push_back(missedWords);
	return result;
}
