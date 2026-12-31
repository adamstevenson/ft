#include "toolStep.h"

#include "exitStatus.h"
#include "fail.h"
#include "ftCall.h"
#include "gitRun.h"
#include "givenValue.h"
#include "outputFilter.h"
#include "pastedJson.h"
#include "pipeTool.h"
#include "stepInput.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>

namespace {
	// How cappedRun::killedAfter() begins.
	const std::string STOPPED = "KILLED after ";

	// ["node", "x.js", "{item}"]: a program and its arguments.
	bool isCommandLine(const Json& step) {
		return step.size() > 0 && step.isList()
			&& std::ranges::all_of(step.items(), [](const Json& word) { return word.isText(); });
	}

	Json filterOf(const Json& step) {
		return step[outputFilter::PARAMETER];
	}
}

Json toolStep::checked(const std::string& label, const Json& given) const {
	Json step = pastedJson::orDecoded(given);
	if(isCommandLine(step)) step = Json::object({{"tool", "exec"}, {"command", step}});
	// ft_pipe's steps are a list, so its one step is often sent as a list of one.
	if(step.isList() && step.size() == 1) step = Json(std::as_const(step).items()[0]);
	if(!std::as_const(step)["tool"].isText()) {
		fail(label + " must be {tool, ...that tool's arguments}"
			+ toolMentions::advice(", e.g. {tool:\"run\", file:\"t.php\"}"));
	}
	const std::string name = mcpTool::stepName(std::as_const(step)["tool"].text());
	step["tool"] = name;
	if(pipeTool::refuses(name)) fail(label + ": " + pipeTool::refusalOf(name));
	const mcpTool* tool = stepToolIn(tools, name);
	if(tool == nullptr) {
		const std::string runners = text::join(" or ", toolMentions::shown({"run", "exec"}));
		std::string programs;
		if(!runners.empty()) programs = ", or a program through " + runners;
		fail(label + ": there is no ft_" + name + " step; a step is one ft tool" + programs);
	}
	std::string refusal;
	if(name == "git") refusal = gitReads::stepRefusal(step, "a step");
	if(refusal.empty()) refusal = stepInput::refusal(step);
	if(refusal.empty() && outputFilter::isGiven(step, *tool)) refusal = outputFilter::refusal(filterOf(step));
	if(!refusal.empty()) fail(label + ": " + refusal);
	return step;
}

const mcpTool& toolStep::toolOf(const Json& step) const {
	return *stepToolIn(tools, step["tool"].text());
}

// A call that fails never reached its tool, or its tool refused it: a failure like any other, so one bad
// item does not end ft_each's other items. When a parameter may be the cause, the tool's parameters follow on a line
// of their own, which ft_each's row would clip. A filter is looked at again here, as an item may have been put into it.
ftResult toolStep::outcome(const Json& step, const std::string& base) const {
	const mcpTool& tool = toolOf(step);
	const toolParameters::reading call = callIn(base, step, tool);
	const bool isFiltered = outputFilter::isGiven(step, tool);
	std::string filterProblem;
	if(isFiltered) filterProblem = outputFilter::refusal(filterOf(step));
	ftResult result;
	const std::optional<ftError> failure = failureOf([&]() {
		if(!call.problem.empty()) fail(call.problem);
		if(!filterProblem.empty()) fail(filterProblem);
		if(tool.outcome) {
			result = tool.outcome(call.arguments);
		} else {
			result = tool.answer(call.arguments);
		}
	});
	if(failure) {
		const toolParameters parameters(tool);
		result = ftResult();
		result.exit = FT_ERROR;
		result.body = parameters.withoutUsage(failure->message);
		const std::string help = parameters.failureHelp(failure->message, call.unknown);
		if(!help.empty()) result.body += "\n" + help;
	}
	if(!isFiltered || !filterProblem.empty()) return result;
	return outputFilter::appliedToResult(result, filterOf(step).text(), givenValue::base(call.arguments));
}

Strings toolStep::notesOn(const Json& step) const {
	return callOf(step, toolOf(step)).notes;
}

std::string toolStep::problemOf(const Json& step) const {
	return callOf(step, toolOf(step)).problem;
}

std::string toolStep::refusalOf(const Json& step, const std::string& base) const {
	const mcpTool& tool = toolOf(step);
	if(!tool.refusal) return "";
	return tool.refusal(callIn(base, step, tool).arguments);
}

toolParameters::reading toolStep::callOf(const Json& step, const mcpTool& tool) const {
	Json call = step;
	call.fields().erase("tool");
	if(outputFilter::isGiven(step, tool)) call.fields().erase(outputFilter::PARAMETER);
	return toolParameters(tool).stepCall(call);
}

// The same, with a base for a step that names none.
toolParameters::reading toolStep::callIn(const std::string& base, const Json& step, const mcpTool& tool) const {
	toolParameters::reading call = callOf(step, tool);
	if(!base.empty()) givenValue::lendBase(call.arguments, Json::object({{"base", base}}));
	return call;
}

bool toolStep::runsProgram(const std::string& tool) {
	return tool == "run" || tool == "exec" || tool == "git";
}

toolStep::status toolStep::statusOf(const std::string& tool, const ftResult& result) {
	if(result.noResult && !runsProgram(tool)) return status::nothing;
	if(result.exit == 0) return status::ok;
	return status::failed;
}

std::string toolStep::statusWord(const std::string& tool, const ftResult& result) {
	switch(statusOf(tool, result)) {
		case status::ok: return "ok";
		case status::nothing: return "nothing";
		default: break;
	}
	const std::string stopped = timeoutWords(tool, result);
	if(!stopped.empty()) return stopped;
	return "exit " + std::to_string(result.exit);
}

// The verdict of a program is its status line, which alone says that its time ran out.
std::string toolStep::timeoutWords(const std::string& tool, const ftResult& result) {
	if(!runsProgram(tool) || !text::startsWith(result.verdict, STOPPED)) return "";
	return result.verdict.substr(0, result.verdict.find(" ("));
}

std::string toolStep::outputOf(const std::string& tool, const ftResult& result) {
	if(runsProgram(tool)) return result.body;
	return result.text();
}

std::string toolStep::wholeLine(const std::string& tool, const ftResult& result) {
	for(const std::string& line : text::split("\n", outputOf(tool, result))) {
		const std::string words = text::trim(line);
		if(!words.empty()) return words;
	}
	const std::string meaning = exitStatus::meaning(result.exit);
	if(meaning.empty() || !timeoutWords(tool, result).empty()) return "no output";
	return meaning;
}

std::string toolStep::oneLine(const std::string& tool, const ftResult& result) {
	return utf8Text::clipped(wholeLine(tool, result), LINE_CLIP);
}

std::string toolStep::excerpt(const std::string& given, std::size_t limit) {
	return excerpt(given, limit, given);
}

std::string toolStep::excerpt(const std::string& given, std::size_t limit, const std::string& whole) {
	Strings lines = textLines::of(given);
	if(lines.size() > limit) lines.resize(limit);
	const std::string shown = text::join("\n", lines);
	const long long moreLines = static_cast<long long>(textLines::of(whole).size()) - static_cast<long long>(lines.size());
	if(moreLines > 0) return shown + "\n… " + quantity::of(moreLines, "more line", "more lines");
	if(given.size() >= whole.size()) return shown;
	const long long moreBytes = static_cast<long long>(whole.size() - given.size());
	return shown + "\n… " + quantity::of(moreBytes, "more byte", "more bytes");
}
