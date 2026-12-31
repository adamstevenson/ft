#include "pipeSteps.h"

#include "fail.h"
#include "ftCall.h"
#include "gitRun.h"
#include "givenValue.h"
#include "outputFilter.h"
#include "pastedJson.h"
#include "pipeTool.h"
#include "regex.h"
#include "stepInput.h"
#include "toolParameters.h"

#include <algorithm>

const Strings pipeStep::TEXT_SLOTS = {"stdin", "file", "files"};
const Strings pipeStep::LIST_SLOTS = {"files", "paths"};

namespace {
	// A failure this long is said in full once a call.
	constexpr std::size_t REPEATED_BYTES = 120;

	std::string quotedJson(const Json& value) {
		return value.encoded({}).value_or("");
	}

	// Takes a field out of the step's arguments; null when the step does not give it.
	Json taken(pipeStep& step, const std::string& field) {
		const Json value = std::as_const(step.arguments)[field];
		step.arguments.fields().erase(field);
		return value;
	}

	void readTool(pipeStep& step, const toolTable& tools) {
		const Json given = taken(step, "tool");
		if(!given.isText()) fail(step.label() + " needs a tool");
		step.name = mcpTool::stepName(given.text());
		if(pipeTool::refuses(step.name)) fail(step.label() + ": " + pipeTool::refusalOf(step.name));
		step.tool = stepToolIn(tools, step.name);
		if(step.tool == nullptr) fail(step.label() + ": there is no ft_" + step.name);
	}

	// A filter that is null is one not given, as it is for a direct call.
	void dropNullFilter(pipeStep& step) {
		if(!std::as_const(step.arguments)[outputFilter::PARAMETER].isNull()) return;
		step.arguments.fields().erase(outputFilter::PARAMETER);
	}

	// show (a content range), mv and cp (the sources) have a from of their own. On their steps from reads a saved
	// output only when it names one an earlier step saved; otherwise it is the tool's.
	void readFrom(pipeStep& step, const Strings& saved) {
		const Json given = std::as_const(step.arguments)["from"];
		const bool isSaved = given.isText() && text::isOneOf(given.text(), saved);
		if(step.tool->takes("from") && !isSaved) return;
		step.arguments.fields().erase("from");
		if(given.isNull()) return;
		if(!isSaved) {
			fail(step.label() + ": no earlier step saves an output as " + quotedJson(given)
				+ "; set as:\"name\" on the step that makes it");
		}
		step.from = given.text();
	}

	bool isPipe(const Json& given) {
		return !given.isNull() && given != Json(false) && given != Json("");
	}

	// The name in the stdin of a step that is piped the output before it says that output again, or asks for another.
	void readStdinBesidePipe(pipeStep& step, const std::string& name) {
		if(name != step.before) {
			fail(step.label() + ": pipe feeds " + step.name + " the output of the step before it, and stdin names the saved "
				"output " + name + "; leave out pipe or stdin");
		}
		step.arguments.fields().erase("stdin");
	}

	// A step whose stdin names a saved output reads it as from does. Any other stdin is the step's own text, but an
	// object or a placeholder such as "{name}", which can only be meant as a name.
	void readStdin(pipeStep& step, const Strings& saved) {
		const Json& arguments = step.arguments;
		const std::string shown = stepInput::shown(arguments);
		const std::string name = stepInput::savedOutputNamed(arguments, saved);
		if(name.empty()) {
			if(!givenValue::isGroup(arguments["stdin"]) && stepInput::placeholderName(arguments["stdin"]).empty()) return;
			std::string known = "no earlier step saves one; set as:\"name\" on the step that makes it";
			if(!saved.empty()) known = "the earlier steps save " + text::join(", ", saved);
			fail(step.label() + ": stdin " + shown + " names no saved output; " + known);
		}
		if(!step.from.empty() && step.from != name) {
			fail(step.label() + ": from is " + quotedJson(step.from) + " and stdin names the saved output " + name
				+ "; give one");
		}
		if(step.from.empty() && isPipe(arguments["pipe"])) {
			readStdinBesidePipe(step, name);
			return;
		}
		step.inputReading = "stdin " + shown + " was read as the saved output of that name: from:\"" + name
			+ "\", pipe:\"text\"";
		step.from = name;
		step.pipe = pipeStep::intake::text;
		step.arguments.fields().erase("stdin");
	}

	// The step ft_each or ft_retry repeats has no from, so a saved output's name there would be fed to it as text.
	void checkInnerStdin(const pipeStep& step, const Strings& saved) {
		const Json inner = pastedJson::orDecoded(step.arguments["step"]);
		if(!step.tool->takes("step") || !givenValue::isGroup(inner)) return;
		std::string refusal = stepInput::refusal(inner);
		const std::string name = stepInput::savedOutputNamed(inner, saved);
		if(!name.empty()) {
			refusal = "stdin names the saved output " + name + ", which the step inside " + step.name + " cannot read; "
				"give it the text, or save under another name";
		}
		if(!refusal.empty()) fail(step.label() + ".step: " + refusal);
	}

	// true is text, as | is, and a step reading a saved output pipes text unless it says files.
	void readPipe(pipeStep& step) {
		const Json given = taken(step, "pipe");
		if(!step.inputReading.empty()) return;
		if(!isPipe(given)) {
			if(!step.from.empty()) step.pipe = pipeStep::intake::text;
			return;
		}
		if(given == Json(true) || given == Json("text")) {
			step.pipe = pipeStep::intake::text;
		} else if(given == Json("files")) {
			step.pipe = pipeStep::intake::files;
		} else {
			fail(step.label() + ": pipe is \"text\" or \"files\", not " + quotedJson(given));
		}
		if(step.index > 0 || !step.from.empty()) return;
		step.pipe = pipeStep::intake::none;
		step.inputReading = "pipe was ignored: no step comes before the first";
	}

	// Text piped to a tool that takes only files is the list of them, one a line.
	void checkIntake(pipeStep& step) {
		const bool takesText = !step.slotAmong(pipeStep::TEXT_SLOTS).empty() || !step.tool->primaryList.empty();
		const bool takesFiles = !step.slotAmong(pipeStep::LIST_SLOTS).empty() || step.tool->takes("file");
		if(step.pipe != pipeStep::intake::none && !takesText && !takesFiles) {
			fail(step.label() + ": " + step.name + " reads no input, so nothing can be piped to it");
		}
		if(step.pipe == pipeStep::intake::text && !takesText) step.pipe = pipeStep::intake::files;
		if(step.pipe == pipeStep::intake::files && !takesFiles) {
			fail(step.label() + ": " + step.name + " takes no files; pipe text to it with pipe:\"text\"");
		}
	}

	// The parameter that piped input fills alone, '' where it joins the step's own list.
	std::string filledSlot(const pipeStep& step) {
		if(step.pipe == pipeStep::intake::files && step.slotAmong(pipeStep::LIST_SLOTS).empty()) return "file";
		if(step.pipe != pipeStep::intake::text || !step.tool->primaryList.empty()) return "";
		const std::string slot = step.slotAmong(pipeStep::TEXT_SLOTS);
		if(text::isOneOf(slot, pipeStep::LIST_SLOTS)) return "";
		return slot;
	}

	void refuseOwnInput(const pipeStep& step) {
		const std::string slot = filledSlot(step);
		if(slot.empty()) return;
		const Json call = toolParameters(*step.tool).stepCall(step.arguments).arguments;
		if(call[slot].isNull() || call[slot] == Json("") || step.standsForInput(call[slot])) return;
		fail(step.label() + ": the piped input goes to " + step.name + " as its " + slot + ", and the step gives a " + slot
			+ " of its own, which would not be read; leave out " + slot + " or pipe");
	}

	void checkArguments(const pipeStep& step) {
		std::string refusal;
		if(step.name == "git") refusal = gitReads::stepRefusal(step.arguments, "a pipe step");
		if(refusal.empty() && outputFilter::isGiven(step.arguments, *step.tool)) {
			refusal = outputFilter::refusal(step.arguments[outputFilter::PARAMETER]);
		}
		if(refusal.empty()) refusal = toolParameters(*step.tool).stepCall(step.arguments).problem;
		if(!refusal.empty()) fail(step.label() + ": " + refusal);
	}

	// The steps as given: a list, an object that is the only step, or one that holds a step in each field.
	Json::List stepsIn(const Json& given) {
		if(given["tool"].isText()) return {given};
		const Json::List steps = givenValue::list(given);
		const bool holdsSteps = given.isList() || (given.isObject() && std::ranges::all_of(steps, &Json::isObject));
		if(steps.empty() || !holdsSteps) {
			fail("steps must be a non-empty list of {tool, pipe?, ...that tool's arguments}");
		}
		return steps;
	}

	// The names some step gives as its from.
	Strings namesRead(const Json::List& steps) {
		Strings names;
		for(const Json& step : steps) {
			if(step["from"].isText()) names.push_back(step["from"].text());
		}
		return names;
	}

	// decode has an as of its own, the format. On its step as is a name only when another step reads that name.
	void readAs(pipeStep& step, const Strings& saved, const Strings& read) {
		if(step.tool->takes("as") && !text::isOneOf(std::as_const(step.arguments)["as"].text(), read)) return;
		const Json given = taken(step, "as");
		if(given.isNull()) return;
		if(!given.isText() || !regex::matches("~^[A-Za-z][\\w-]*$~", given.text())) {
			fail(step.label() + ": as names an output with a letter, then letters, digits, _ or -");
		}
		step.as = given.text();
		if(text::isOneOf(step.as, saved)) {
			fail(step.label() + ": an output is already saved as " + step.as + "; give this one another name");
		}
	}

	void readStep(pipeStep& step, const toolTable& tools, const Strings& saved, const Strings& read) {
		readTool(step, tools);
		dropNullFilter(step);
		readFrom(step, saved);
		readStdin(step, saved);
		checkInnerStdin(step, saved);
		readPipe(step);
		checkIntake(step);
		refuseOwnInput(step);
		checkArguments(step);
		readAs(step, saved, read);
	}
}

std::string pipeStep::slotAmong(const Strings& parameters) const {
	for(const std::string& parameter : parameters) {
		if(tool->takes(parameter)) return parameter;
	}
	return "";
}

bool pipeStep::standsForInput(const Json& value) const {
	std::string input = from;
	if(input.empty()) input = before;
	return !input.empty() && stepInput::placeholderName(value) == input;
}

std::string stepFailures::saidOnce(const std::string& failure) {
	const std::size_t colon = failure.find(": ");
	if(colon == text::npos || failure.size() < REPEATED_BYTES) return failure;
	const std::string label = failure.substr(0, colon);
	const auto [first, isNew] = firstToSay.emplace(failure.substr(colon), label);
	if(isNew) return failure;
	return label + ": failed as " + first->second + " did";
}

std::vector<pipeStep> pipeSteps::in(const Json& arguments, const toolTable& tools) {
	const Json::List given = stepsIn(pastedJson::orDecoded(arguments["steps"]));
	const Strings read = namesRead(given);
	std::vector<pipeStep> steps;
	Strings saved;
	Strings problems;
	stepFailures failures;
	for(const Json& entry : given) {
		pipeStep step;
		step.index = steps.size();
		step.arguments = entry;
		if(!steps.empty()) step.before = steps.back().as;
		const std::optional<ftError> failure = failureOf([&]() { readStep(step, tools, saved, read); });
		if(failure) {
			problems.push_back(failures.saidOnce(failure->message));
			// A later step that reads its output has nothing wrong of its own.
			step.as = entry["as"].text();
		}
		if(!step.as.empty()) saved.push_back(step.as);
		steps.push_back(step);
	}
	if(!problems.empty()) fail(text::join("\n", problems));
	return steps;
}
