#include "stepInput.h"

#include "fail.h"
#include "givenValue.h"
#include "regex.h"
#include "toolMentions.h"

namespace {
	// A whole text shaped like a placeholder; its one group that took part is the name inside.
	const std::string PLACEHOLDER = R"re(~^\s*(?:[$#@%]?\{\{?\s*([A-Za-z_][\w.-]*)\s*\}?\}|\$([A-Za-z_]\w*)|)re"
		R"re(from:\s*([A-Za-z_][\w.-]*)|__FROM_([A-Za-z][\w-]*)__)\s*$~)re";
}

std::string stepInput::textOf(const Json& arguments) {
	const std::string problem = refusal(arguments);
	if(!problem.empty()) fail(problem);
	return givenValue::text(arguments, "stdin");
}

std::string stepInput::refusal(const Json& arguments) {
	const Json& input = arguments["stdin"];
	if(input.isBool()) return givenValue::booleanRefusal("stdin", input);
	if(!givenValue::isGroup(input)) return "";
	return "stdin is text, not " + shown(arguments)
		+ toolMentions::advice("; only an ft_pipe step reads a saved output, with from:\"name\"");
}

std::string stepInput::savedOutputNamed(const Json& arguments, const Strings& saved) {
	const Json& input = arguments["stdin"];
	const Json* name = &input;
	if(givenValue::isGroup(input)) name = &input["from"];
	if(name->isText() && text::isOneOf(name->text(), saved)) return name->text();
	const std::string placeholder = placeholderName(input);
	if(text::isOneOf(placeholder, saved)) return placeholder;
	return "";
}

std::string stepInput::placeholderName(const Json& value) {
	if(!value.isText()) return "";
	const std::optional<regex::match> found = regex::first(PLACEHOLDER, value.text());
	if(!found) return "";
	return (*found)[1] + (*found)[2] + (*found)[3] + (*found)[4];
}

std::string stepInput::shown(const Json& arguments) {
	return arguments["stdin"].plain();
}
