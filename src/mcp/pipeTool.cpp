#include "pipeTool.h"

#include "alikeBlocks.h"
#include "cappedRun.h"
#include "fail.h"
#include "files.h"
#include "givenPath.h"
#include "givenValue.h"
#include "outputFilter.h"
#include "pipeSteps.h"
#include "regex.h"
#include "replyBudget.h"
#include "showTool.h"
#include "temporaryFile.h"
#include "toolMentions.h"
#include "toolParameters.h"
#include "toolStep.h"
#include "wording.h"

#include <algorithm>
#include <map>

const Strings pipeTool::NOT_STEPS = {"batch", "write", "rm", "replace", "rs", "pipe"};

namespace {
	using segment = std::vector<pipeStep>;

	// Those of NOT_STEPS that are no edit of a file's text.
	const Strings CALLED_ALONE = {"rm", "rs"};
	// The tools that read a folder as readily as a file, so a listing's folders are piped to them too.
	const Strings FOLDER_READERS = {"stat", "ls", "du", "find"};
	// The argument that names a step in its segment's label, first one present wins.
	const Strings LABEL_KEYS = {"pattern", "name", "command", "file", "args", "paths", "files", "dir"};
	const std::string PIPED_LABEL = "(piped)";
	// The limit a feeding step runs with when it sets none. A tool's own default (grep's 100, ls's 50) caps
	// what a reader is shown; a step whose output another step reads must hand on all of it, as grep | awk does, or the
	// next step counts a cut list as data.
	constexpr int FEEDING_LIMIT = 1000000;
	// An output a later step reads is shown too when it is no longer than this, its verdict included: that costs about the
	// hundred tokens of the step a model would add to see it.
	constexpr long long SHORT_LINES = 5;
	constexpr std::size_t SHORT_BYTES = 400;
	const std::string SEGMENT_DELIMITER = "\n----\n";
	// What the list of parameters says of one whose name lets a wrong value be guessed.
	const std::map<std::string, std::string> REMARKS = {{"run.code", " [PHP]"}, {"exec.command", " [no shell]"}};
	const std::string MISSED_INPUT_NOTE =
		"it read its stdin and got no input; pipe:\"text\" feeds it the output before it";

	long long lineCount(const std::string& text) {
		if(text.empty()) return 0;
		return text::countOf(text::trimRight(text, "\n"), "\n") + 1;
	}

	std::string linesWords(const std::string& text) {
		return quantity::of(lineCount(text), "line", "lines");
	}

	bool isShort(const std::string& text) {
		return text.size() <= SHORT_BYTES && lineCount(text) <= SHORT_LINES;
	}

	// The folder a line is, for the tools that read folders; '' for none.
	std::string folderOnLine(const std::string& line, const std::string& base, const std::string& tool) {
		if(line.empty() || !text::isOneOf(tool, FOLDER_READERS)) return "";
		const std::string path = givenPath::under(base, line);
		if(!files::isFolder(path)) return "";
		return path;
	}

	// A file one output line names: the whole line (grep files_only, a show header), the part before the first
	// colon (a grep or index row), or the last field (an ls row). '' for none.
	std::string pathOnLine(const std::string& line, const std::string& base) {
		if(line.empty()) return "";
		std::string beforeColon;
		if(text::contains(line, ":")) beforeColon = line.substr(0, line.find(':'));
		for(const std::string& candidate : {line, beforeColon, regex::split("~\\s+~", line).back()}) {
			const std::string path = givenPath::under(base, candidate);
			if(!candidate.empty() && files::isFile(path)) return path;
		}
		return "";
	}

	// The existing files a step's output names for the tool that reads them, in order and once each.
	Strings pathsIn(const std::string& output, const std::string& base, const std::string& tool) {
		Strings paths;
		for(const std::string& given : text::split("\n", output)) {
			const std::string line = text::trim(given);
			std::string path = folderOnLine(line, base, tool);
			if(path.empty()) path = pathOnLine(line, base);
			if(!path.empty()) paths.push_back(path);
		}
		return givenValue::distinct(paths);
	}

	// The files a result names: its own list when its tool keeps one, else read out of its text; and the folders a listing
	// named after them when the tool reads folders.
	Strings filesOf(const ftResult& result, const Json& call, const std::string& tool) {
		Strings paths;
		if(result.files) {
			paths = *result.files;
		} else {
			paths = pathsIn(result.text(), givenValue::base(call), tool);
		}
		if(text::isOneOf(tool, FOLDER_READERS)) givenValue::append(paths, result.folders);
		return paths;
	}

	std::string pathsWords(const Strings& paths) {
		const long long count = static_cast<long long>(paths.size());
		if(std::ranges::any_of(paths, files::isFolder)) return quantity::of(count, "path", "paths");
		return quantity::of(count, "file", "files");
	}

	// How much a piped step was handed: "40 lines", "3 files".
	std::string intakeWords(const pipeStep& step, const ftResult& input, const Json& call) {
		if(step.pipe == pipeStep::intake::text) return linesWords(input.data);
		return pathsWords(filesOf(input, call, step.name));
	}

	// Why a pipe:"files" step got nothing: the step before named no file, or only folders this tool does not read.
	std::string noFilesWords(const std::string& tool, const Strings& folders) {
		if(folders.empty()) return "the previous step named no file that exists";
		return "the previous step named only " + quantity::of(folders.size(), "folder", "folders")
			+ ", which ft_" + tool + " does not read"
			+ toolMentions::advice("; folders are for ", ", ", {"ft_stat", "ft_ls", "ft_du", "ft_find"});
	}

	std::string namingArgument(const Json& arguments) {
		for(const std::string& key : LABEL_KEYS) {
			const Json& value = arguments[key];
			if(value.isNull()) continue;
			if(key == "file") return files::nameOf(value.text());
			return text::join(" ", givenValue::texts(value));
		}
		return "";
	}

	std::string stepWords(const pipeStep& step) {
		std::string words = step.name;
		const std::string argument = namingArgument(step.arguments);
		// An argument with a space or a | is quoted, so a pattern like a|b is not read as a pipe stage.
		if(argument.find_first_of(" \t|") != text::npos) {
			words += " \"" + argument + "\"";
		} else {
			words = text::trim(words + " " + argument);
		}
		if(!step.from.empty()) words += " < " + step.from;
		if(!step.as.empty()) words += " as " + step.as;
		return words;
	}

	// "# run tests.php | grep FAIL — 40 lines in": each step with the argument that names it, and how much the
	// last piped step was handed.
	std::string labelOf(const segment& steps, const std::string& intake) {
		Strings names;
		for(const pipeStep& step : steps) names.push_back(stepWords(step));
		std::string label = "# " + text::join(" | ", names);
		if(!intake.empty()) label += " — " + intake + " in";
		return label;
	}

	// "steps[1] (run): exit 5 (0.02s, timeout 300s)", and under a program step what it wrote to stderr, which
	// is shown here because only its stdout is handed on.
	std::string feedingLine(const pipeStep& step, const ftResult& result) {
		const std::string line = step.namedLabel() + ": " + result.verdict;
		if(result.errors.empty()) return line;
		return line + "\n" + text::trimRight(cappedRun::errorsSection(result.errors), "\n");
	}

	// Piped text as the tool's primary list: one item per non-empty line, after the step's own items.
	ftResult calledOnItems(const mcpTool& tool, Json call, const std::string& piped) {
		Json::List items = givenValue::list(std::as_const(call)[tool.primaryList]);
		for(const std::string& line : text::split("\n", piped)) {
			const std::string item = text::trim(line);
			if(!item.empty()) items.push_back(item);
		}
		call[tool.primaryList] = items;
		return tool.answer(call);
	}

	// The temporary file's path taken out of a result: a row begins with the label in its place, and a header names it
	// (piped). It is shown whole, and relative to base when base holds it; the whole path goes first, as it is longer.
	void hideFile(ftResult& result, const std::string& file, const std::string& base, const std::string& rowLabel) {
		Strings names = {file};
		if(files::isInside(file, base)) names.push_back(files::below(base, file));
		for(const std::string& name : names) {
			result.verdict = text::replace(name, PIPED_LABEL, result.verdict);
			for(std::string* part : {&result.body, &result.data}) {
				*part = text::replace(name, PIPED_LABEL, text::replace(name + ":", rowLabel, *part));
			}
		}
		if(result.files) std::erase(*result.files, file);
		// The file is gone when the answer has to be shortened.
		result.within = nullptr;
	}

	// The paths the step names itself, taken out of its call: they are read before the piped ones.
	Strings takenPaths(const pipeStep& step, Json& call, const std::string& slot) {
		Strings paths = givenValue::texts(call, "file");
		call.fields().erase("file");
		givenValue::append(paths, givenValue::texts(call, slot));
		call.fields().erase(slot);
		std::erase_if(paths, [&](const std::string& path) { return step.standsForInput(path); });
		return paths;
	}

	// Piped text goes to the tool's stdin, or in as a temporary file. A tool that tags rows as anchors is asked
	// not to, since the temporary file is no anchor.
	ftResult calledOnText(const pipeStep& step, Json call, const std::string& piped) {
		const std::string slot = step.slotAmong(pipeStep::TEXT_SLOTS);
		if(slot == "stdin") {
			call[slot] = piped;
			return step.tool->answer(call);
		}
		const temporaryFile file("ft-pipe-");
		if(file.path().empty() || !files::write(file.path(), piped)) {
			fail("cannot make a temporary file for the piped text: " + files::lastProblem());
		}
		Strings paths;
		if(slot == "files") paths = takenPaths(step, call, slot);
		// A row of the only file read needs no name.
		std::string rowLabel;
		if(!paths.empty()) rowLabel = PIPED_LABEL + ":";
		paths.push_back(file.path());
		call[slot] = file.path();
		if(slot == "files") call[slot] = paths;
		if(step.tool->takes("plain")) call["plain"] = true;
		ftResult result = step.tool->answer(call);
		hideFile(result, file.path(), givenValue::base(call), rowLabel);
		return result;
	}

	// show's ranges (last, start/end, around, from/to, bytes, hex) read part of one file, so piped files are shown
	// one call each with the range applied: the last 5 lines of every file a step named.
	bool readsPartOfOneFile(const pipeStep& step, const Json& call) {
		if(step.name != "show") return false;
		return std::ranges::any_of(showTool::SINGLE_FILE_OPTIONS,
			[&](const std::string& option) { return call.has(option); });
	}

	// One call per path. A path the tool fails on reports in its place; the step fails only when every path does.
	ftResult calledOnEach(const pipeStep& step, Json call, const Strings& paths) {
		std::vector<ftResult> results;
		Strings failures;
		for(const std::string& path : paths) {
			call["file"] = path;
			ftResult result;
			const std::optional<ftError> failure = failureOf([&]() { result = step.tool->answer(call); });
			if(failure) {
				failures.push_back(path + ": " + failure->message);
				result.verdict = failures.back();
			} else if(result.source.empty()) {
				result.source = path;
			}
			results.push_back(result);
		}
		if(failures.size() == results.size()) fail(text::join("\n", failures));
		const std::string verdict = quantity::of(paths.size(), "file", "files")
			+ ", one call each";
		return ftResult::joined(verdict, results, "\n");
	}

	ftResult calledOnFiles(const pipeStep& step, Json call, const ftResult& input) {
		const Strings piped = filesOf(input, call, step.name);
		if(piped.empty()) fail(noFilesWords(step.name, input.folders));
		const std::string slot = step.slotAmong(pipeStep::LIST_SLOTS);
		if(slot.empty()) return calledOnEach(step, call, piped);
		Strings paths = takenPaths(step, call, slot);
		givenValue::append(paths, piped);
		if(readsPartOfOneFile(step, call)) return calledOnEach(step, call, paths);
		call[slot] = paths;
		return step.tool->answer(call);
	}

	ftResult called(const pipeStep& step, const Json& call, const ftResult& input) {
		if(step.pipe == pipeStep::intake::files) return calledOnFiles(step, call, input);
		if(step.pipe == pipeStep::intake::none) return step.tool->answer(call);
		if(!step.tool->primaryList.empty()) return calledOnItems(*step.tool, call, input.data);
		return calledOnText(step, call, input.data);
	}

	// One ft_pipe call: its steps, and the outputs they have saved so far.
	class pipeRun {
	public:
		pipeRun(std::vector<pipeStep> given, const Json& base) : allSteps(std::move(given)), base(base) {
			for(const pipeStep& step : allSteps) namesRead.push_back(step.from);
			for(const pipeStep& step : allSteps) {
				if(isUnfed(step)) unfedSteps.push_back(step.index);
			}
		}

		ftResult result() {
			std::vector<ftResult> answers;
			Strings failures;
			long long unfound = 0;
			for(const segment& steps : segments()) {
				ftResult answer;
				const std::optional<ftError> failure = failureOf([&]() { answer = answerOf(steps); });
				if(failure) {
					answer = ftResult();
					answer.verdict = said.saidOnce(failure->message);
					failures.push_back(answer.verdict);
				} else if(answer.noResult) {
					unfound++;
				}
				answers.push_back(std::move(answer));
			}
			const long long count = static_cast<long long>(answers.size());
			const long long failed = static_cast<long long>(failures.size());
			if(failed == count) fail(text::join("\n", failures));
			const std::string verdict = verdictOf(count, unfound, failed);
			ftResult result = ftResult::joined(verdict, answers, SEGMENT_DELIMITER);
			result.within = [verdict, answers](std::size_t bytes) { return shortened(verdict, answers, bytes); };
			return result;
		}

	private:
		std::vector<pipeStep> allSteps;
		Json base;
		Strings namesRead;
		std::map<std::string, ftResult> saved;
		// For each name not saved, why not.
		std::map<std::string, std::string> unsaved;
		// The steps that may have missed the output before them; emptied by the one note a call.
		std::vector<std::size_t> unfedSteps;
		stepFailures said;

		// The answers of the segments, as many as fit in one reply.
		static ftResult shortened(const std::string& verdict, std::vector<ftResult> answers, std::size_t bytes) {
			const std::size_t total = answers.size();
			const std::size_t count = replyBudget::countFitting(answers, bytes, SEGMENT_DELIMITER.size());
			answers.resize(count);
			const std::size_t room = bytes - std::min(bytes, count * SEGMENT_DELIMITER.size());
			ftResult shorter = ftResult::joined(verdict, replyBudget::fittedTogether(answers, room), SEGMENT_DELIMITER);
			if(count < total) shorter.notes.push_back(replyBudget::cutNote(count, total, "segments"));
			return shorter;
		}

		// Whether a step is given no input, though it takes a stdin and no step reads the output just before it.
		bool isUnfed(const pipeStep& step) const {
			if(step.index == 0 || step.pipe != pipeStep::intake::none || !step.tool->takes("stdin")) return false;
			const pipeStep& before = allSteps[step.index - 1];
			if(isReadLater(before)) return false;
			const Json& given = step.arguments["stdin"];
			if(given.isNull()) return true;
			// An empty stdin is meant, unless the step before saved an output that nothing reads. Measured: Haiku 4.5 ran
			// extract, transform and load so, and reported the 0 records that load had stored of nothing.
			return given == Json("") && !before.as.empty();
		}

		bool isReadLater(const pipeStep& step) const {
			return !step.as.empty() && text::isOneOf(step.as, namesRead);
		}

		// A step without pipe, or one reading a saved output, starts a segment; a piped step joins the last.
		std::vector<segment> segments() const {
			std::vector<segment> grouped;
			for(const pipeStep& step : allSteps) {
				if(step.pipe == pipeStep::intake::none || !step.from.empty()) grouped.emplace_back();
				grouped.back().push_back(step);
			}
			return grouped;
		}

		// "2 segments: 1 answered, 1 found nothing".
		static std::string verdictOf(long long count, long long unfound, long long failed) {
			Strings parts;
			if(count > unfound + failed) parts.push_back(std::to_string(count - unfound - failed) + " answered");
			if(unfound > 0) parts.push_back(std::to_string(unfound) + " found nothing");
			if(failed > 0) parts.push_back(std::to_string(failed) + " failed");
			return quantity::of(count, "segment", "segments") + ": " + text::join(", ", parts);
		}

		// Its # label is the verdict; the body is each feeding step's verdict, then the last step's output; the notes
		// are every step's. A program step (run, exec, git) always shows its exit status and what it wrote to stderr,
		// as only its stdout flows on; a segment of program steps alone ends with every exit status, as bash's
		// PIPESTATUS holds them.
		ftResult answerOf(const segment& steps) {
			ftResult last;
			std::string intake;
			Strings shown;
			Strings notes;
			Strings exits;
			for(std::size_t position = 0; position < steps.size(); position++) {
				const pipeStep& step = steps[position];
				const bool isLast = position + 1 == steps.size();
				const bool feeds = !isLast || isReadLater(step);
				const toolParameters::reading call = callOf(step, feeds);
				const std::optional<ftError> failure = failureOf([&]() { last = outcomeOf(step, call.arguments, last, intake); });
				if(failure) {
					markUnsaved(steps, position, step.label() + " failed");
					const toolParameters parameters(*step.tool);
					std::string help = parameters.failureHelp(failure->message, call.unknown);
					if(!help.empty()) help = "; " + help;
					fail(step.namedLabel() + ": " + parameters.withoutUsage(failure->message) + help);
				}
				// Its reader gets all of it, so no note may say that some was cut.
				if(feeds) last = cappedRun::uncut(std::move(last));
				addNotes(notes, step, inputNotes(step, last));
				addNotes(notes, step, call.notes);
				addNotes(notes, step, last.notes);
				if(last.noResult) {
					markUnsaved(steps, position, step.label() + " found nothing");
					shown.push_back(stopWords(steps, position, intake, last.verdict));
					if(!text::trim(last.body).empty()) shown.push_back(text::trimRight(last.body, "\n"));
					last = ftResult::nothing("");
					break;
				}
				if(!step.as.empty()) saved[step.as] = last;
				if(toolStep::runsProgram(step.name)) exits.push_back(std::to_string(last.exit));
				if(isLast) {
					if(!feeds) alikeBlocks::foldIn(last, step.name);
					shown.push_back(lastShown(step, last));
				} else {
					shown.push_back(feedingLine(step, last));
				}
			}
			if(steps.size() > 1 && exits.size() == steps.size()) shown.push_back("exits: " + text::join(",", exits));
			ftResult answer;
			answer.verdict = labelOf(steps, intake);
			answer.body = text::join("\n", shown);
			answer.data = last.data;
			answer.files = last.files;
			answer.notes = notes;
			answer.noResult = last.noResult;
			const pipeStep& lastStep = steps.back();
			if(last.within && !isReadLater(lastStep)) answer.within = shorterEnding(answer, lastStep, last);
			return answer;
		}

		// The segment's answer with its last step's output as that shortens itself.
		static std::function<ftResult(std::size_t)> shorterEnding(const ftResult& answer, const pipeStep& step,
			const ftResult& last) {
			return [answer, step, last](std::size_t bytes) {
				const std::string shown = last.withoutNotes();
				const std::size_t besides = answer.text().size() - last.text().size();
				const ftResult fitted = replyBudget::fitted(last, bytes - std::min(bytes, besides));
				ftResult shorter = answer;
				shorter.within = nullptr;
				shorter.body = answer.body.substr(0, answer.body.size() - shown.size()) + fitted.withoutNotes();
				Strings added = fitted.notes;
				std::erase_if(added, [&](const std::string& note) { return text::isOneOf(note, last.notes); });
				addNotes(shorter.notes, step, added);
				return shorter;
			};
		}

		// A step's call as its tool takes it, the output filter taken off, and with no display cap when a
		// later step reads its output; a limit the step sets itself still holds, as | head does.
		toolParameters::reading callOf(const pipeStep& step, bool feeds) const {
			Json arguments = step.arguments;
			givenValue::lendBase(arguments, Json::object({{"base", base}}));
			if(outputFilter::isGiven(arguments, *step.tool)) arguments.fields().erase(outputFilter::PARAMETER);
			toolParameters::reading call = toolParameters(*step.tool).stepCall(arguments);
			const bool isCapped = step.tool->takes("limit") && std::as_const(call.arguments)["limit"].isNull();
			if(feeds && isCapped) call.arguments["limit"] = FEEDING_LIMIT;
			return call;
		}

		ftResult outcomeOf(const pipeStep& step, const Json& call, const ftResult& previous, std::string& intake) const {
			const ftResult* input = &previous;
			if(!step.from.empty()) input = &savedOutput(step.from);
			if(step.pipe != pipeStep::intake::none) intake = intakeWords(step, *input, call);
			ftResult result = called(step, call, *input);
			if(!outputFilter::isGiven(step.arguments, *step.tool)) return result;
			const std::string pattern = step.arguments[outputFilter::PARAMETER].text();
			return outputFilter::appliedToResult(result, pattern, givenValue::base(call));
		}

		const ftResult& savedOutput(const std::string& name) const {
			const auto output = saved.find(name);
			if(output != saved.end()) return output->second;
			const auto reason = unsaved.find(name);
			if(reason == unsaved.end()) fail(name + " has no output, because its step did not run");
			fail(name + " has no output, because " + reason->second);
		}

		// The names this segment would have saved from a position on, with why they were not.
		void markUnsaved(const segment& steps, std::size_t position, const std::string& reason) {
			for(; position < steps.size(); position++) unsaved[steps[position].as] = reason;
		}

		// What the reply says of the input a step got: that it was not read as written, or, once a call, that the step
		// looked for input it was not given.
		Strings inputNotes(const pipeStep& step, const ftResult& result) {
			if(!step.inputReading.empty()) return {step.inputReading};
			if(!result.missedInput || std::ranges::find(unfedSteps, step.index) == unfedSteps.end()) return {};
			unfedSteps.clear();
			return {MISSED_INPUT_NOTE};
		}

		// "steps[0] (grep): capped at 5 matches; …"
		static void addNotes(Strings& notes, const pipeStep& step, const Strings& added) {
			for(const std::string& note : added) notes.push_back(step.namedLabel() + ": " + note);
		}

		// "steps[1] (grep): no matches in the 40 lines from steps[0] (run); steps[2] did not run", with the step's
		// own noResult sentence.
		static std::string stopWords(const segment& steps, std::size_t position, const std::string& intake,
			const std::string& nothing) {
			const pipeStep& step = steps[position];
			std::string words = step.namedLabel() + ": " + nothing;
			if(!step.from.empty()) words += " in the " + intake + " of " + step.from;
			if(position > 0) words += " in the " + intake + " from " + steps[position - 1].namedLabel();
			Strings skipped;
			for(std::size_t later = position + 1; later < steps.size(); later++) skipped.push_back(steps[later].label());
			if(!skipped.empty()) words += "; " + text::join(", ", skipped) + " did not run";
			return words;
		}

		// The last step's output. One a later step reads shows the name to read it by, in place of all but a short output; a
		// program step keeps its exit status and any other its verdict line, which holds what the rows do not say ("24
		// regular files (25 names: 1 file has 2 names)").
		std::string lastShown(const pipeStep& step, const ftResult& result) const {
			const std::string output = result.withoutNotes();
			const bool isProgram = toolStep::runsProgram(step.name);
			std::string shown = output;
			if(isProgram) shown = step.namedLabel() + ": " + output;
			if(!isReadLater(step)) return shown;
			if(!isShort(output)) {
				shown = text::trim(result.verdict);
				if(isProgram) shown = feedingLine(step, result);
			}
			if(!shown.empty()) shown += "\n";
			return shown + "(saved as " + step.as + ": " + linesWords(result.data) + "; read it with from:\"" + step.as + "\")";
		}
	};

	// "action*=list|extract", "paths", ... in the schema's order, base and filter left out unless the tool requires them.
	std::string signatureOf(const mcpTool& tool) {
		const Json schema = outputFilter::servedSchema(tool);
		const Strings required = schema["required"].texts();
		const std::string stepName = mcpTool::stepName(tool.name);
		Strings parameters;
		for(const auto& [name, property] : schema["properties"].fields()) {
			const bool isRequired = text::isOneOf(name, required);
			if(!isRequired && (name == "base" || name == outputFilter::PARAMETER)) continue;
			std::string parameter = name;
			if(isRequired) parameter += toolParameters::REQUIRED_MARK;
			if(property.has("enum")) parameter += "=" + text::join("|", property["enum"].texts());
			const auto remark = REMARKS.find(stepName + "." + name);
			if(remark != REMARKS.end()) parameter += remark->second;
			parameters.push_back(parameter);
		}
		return stepName + "(" + text::join(",", parameters) + ")";
	}
}

ftResult pipeTool::run(const Json& arguments) const {
	return pipeRun(pipeSteps::in(arguments, tools), arguments["base"]).result();
}

bool pipeTool::refuses(const std::string& stepName) {
	return text::isOneOf(stepName, refusedNames());
}

Strings pipeTool::refusedNames() {
	return toolMentions::shown(NOT_STEPS);
}

std::string pipeTool::refusalOf(const std::string& stepName) {
	const std::string refused = stepName + " cannot be a step, so no step ran; ";
	if(stepName == "pipe") return refused + "put its steps in this call";
	if(text::isOneOf(stepName, CALLED_ALONE)) return refused + "call ft_" + stepName + " by itself";
	return refused + "an edit is a call of its own" + toolMentions::advice(", of ", " or ", {"ft_batch", "ft_write"})
		+ ", where a hook on that tool sees it";
}

std::string pipeTool::signaturesOf(const toolTable& tools) {
	Strings signatures;
	Strings unfiltered;
	for(const std::shared_ptr<const mcpTool>& tool : tools) {
		const std::string step = mcpTool::stepName(tool->name);
		if(refuses(step)) continue;
		signatures.push_back(signatureOf(*tool));
		if(!outputFilter::appliesTo(*tool)) unfiltered.push_back(step);
	}
	std::string shared = " required; every tool also takes base and filter";
	if(!unfiltered.empty()) shared += " (no filter: " + text::join(", ", unfiltered) + ")";
	return std::string("Parameters, ") + toolParameters::REQUIRED_MARK + shared + ": " + text::join(" ", signatures);
}
