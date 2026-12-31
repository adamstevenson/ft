#include "toolParameters.h"

#include "copiedQuotes.h"
#include "ftApp.h"
#include "ftSchema.h"
#include "givenValue.h"
#include "regex.h"
#include "schemaTypes.h"
#include "toolMentions.h"

#include <algorithm>

namespace {
	// Every call takes base, so it is never unknown and never listed.
	const std::string SHARED = "base";
	const std::string ONE_FILE = "file";
	const std::string SAVED_OUTPUT = "as";
	const std::string INPUT = "stdin";
	// "ft: usage: ft kill [flags] [pid...]: give a pattern, pids, or both", with what follows the form of the call.
	const std::string USAGE = "~^(?:ft: )?usage: ft (?:[^:]|:(?! ))*(?:: (.+))?$~s";

	std::string savedOutputHelp() {
		return toolMentions::advice("; as= saves an output inside one ft_pipe call only")
			+ toolMentions::advice("; to compare a folder before and after a run, ft_snapshot action=\"save\", then "
				"action=\"diff\"");
	}

	bool isTrue(const Json& flag) {
		static const Json::List values = {true, "true", 1, "1"};
		return std::ranges::find(values, flag) != values.end();
	}

	// A parameter given as null is not given, so it stands in the way of no other name for it.
	void dropNulls(const mcpTool& tool, Json& arguments) {
		for(const std::string& name : givenValue::keys(arguments)) {
			if(tool.takes(name) && std::as_const(arguments)[name].isNull()) arguments.fields().erase(name);
		}
	}

	// sort=false for an optional text is that text not given. A required text and stdin are what the tool works on, so
	// there a false is left to be refused.
	void dropFalseTexts(const mcpTool& tool, Json& arguments) {
		const Strings required = tool.inputSchema["required"].texts();
		for(const std::string& name : givenValue::keys(arguments)) {
			if(std::as_const(arguments)[name] != Json(false) || tool.parameters()[name]["type"] != Json("string")) continue;
			if(name != INPUT && !text::isOneOf(name, required)) arguments.fields().erase(name);
		}
	}

	// Whether true switches on the mode that a path parameter names the folder of, as ft_link takes broken=true.
	bool isMode(const mcpTool& tool, const std::string& name) {
		const ftCommand* command = ftApp::commandNamed(mcpTool::stepName(tool.name));
		if(command == nullptr) return false;
		const Json spec = command->spec();
		const Json& definition = spec["params"][name];
		return definition["cli"] == Json("positional") && definition.has("flag");
	}

	// The schema's parameters less the modes that are given as true, which are no text by mistake.
	Json withoutModes(const mcpTool& tool, const Json& arguments) {
		Json parameters = tool.parameters();
		for(const auto& [name, given] : arguments.fields()) {
			const bool isTrueText = given == Json(true) && tool.parameters()[name]["type"] == Json("string");
			if(isTrueText && isMode(tool, name)) parameters.fields().erase(name);
		}
		return parameters;
	}

	// The file set's other name when the tool declares it and not the given one; '' otherwise.
	std::string declaredFileSet(const mcpTool& tool, const std::string& given) {
		if(tool.takes(given)) return "";
		for(const std::string& name : sharedParams::FILE_SETS) {
			if(tool.takes(name)) return name;
		}
		return "";
	}

	// A file set given by its other name under the tool's own, joined to its own value when the call gave both.
	void renameFileSet(const mcpTool& tool, Json& arguments) {
		for(const std::string& given : sharedParams::FILE_SETS) {
			const std::string own = declaredFileSet(tool, given);
			if(own.empty() || !arguments.has(given)) continue;
			const Json value = arguments[given];
			if(arguments.has(own)) {
				Json::List joined = givenValue::list(arguments[own]);
				for(const Json& item : givenValue::list(value)) joined.push_back(item);
				arguments[own] = joined;
			} else {
				arguments[own] = value;
			}
			arguments.fields().erase(given);
		}
	}
}

toolParameters::reading toolParameters::named(const Json& arguments) const {
	reading read;
	read.arguments = arguments;
	if(!takesAnyName()) dropNulls(tool, read.arguments);
	renameFileSet(tool, read.arguments);
	readOneFile(read.arguments);
	readSynonyms(read);
	readValueFlags(read);
	readFileFlags(read);
	dropCovered(read);
	readValues(read);
	read.unknown = unknownIn(read.arguments);
	return read;
}

// files=["a.csv"] for file="a.csv". A list of several is left to be refused, as such a tool answers on one.
void toolParameters::readOneFile(Json& arguments) const {
	if(!tool.takes(ONE_FILE)) return;
	for(const std::string& given : sharedParams::FILE_SETS) {
		if(tool.takes(given) || !arguments.has(given) || arguments.has(ONE_FILE)) continue;
		const Json::List listed = givenValue::list(arguments[given]);
		if(listed.size() != 1 || !listed[0].isText()) continue;
		arguments[ONE_FILE] = listed[0];
		arguments.fields().erase(given);
	}
}

void toolParameters::readSynonyms(reading& read) const {
	for(const auto& [given, own] : tool.synonyms.fields()) {
		const std::string name = own.text();
		if(!read.arguments.has(given) || read.arguments.has(name)) continue;
		const Json value = read.arguments[given];
		read.arguments[name] = value;
		read.arguments.fields().erase(given);
		read.notes.push_back("read " + given + " as " + name + ", the name " + tool.name + " gives it");
	}
}

// list=true for action="list": only where the parameter itself is not given, and only the first such flag.
void toolParameters::readValueFlags(reading& read) const {
	for(const auto& [own, values] : tool.valueFlags.fields()) {
		if(read.arguments.has(own)) continue;
		for(const std::string& value : values.texts()) {
			if(!isTrue(std::as_const(read.arguments)[value])) continue;
			read.arguments[own] = value;
			read.arguments.fields().erase(value);
			read.notes.push_back("read " + value + "=true as " + own + "=\"" + value + "\", the way " + tool.name + " takes it");
			break;
		}
	}
}

// file="a" with change=true for change="a": the flag says what is awaited of the path that file names.
void toolParameters::readFileFlags(reading& read) const {
	const Json file = std::as_const(read.arguments)["file"];
	if(!file.isText()) return;
	for(const std::string& flag : tool.fileFlags.texts()) {
		if(!isTrue(std::as_const(read.arguments)[flag])) continue;
		read.arguments[flag] = file;
		read.arguments.fields().erase("file");
		read.notes.push_back("read file with " + flag + "=true as " + flag + "=\"" + file.text() + "\"");
		return;
	}
}

void toolParameters::dropCovered(reading& read) const {
	for(const auto& [given, covered] : tool.coveredParams.fields()) {
		const Json::List& values = covered["values"].items();
		if(!read.arguments.has(given) || std::ranges::find(values, std::as_const(read.arguments)[given]) == values.end()) {
			continue;
		}
		read.arguments.fields().erase(given);
		read.notes.push_back(covered["note"].text());
	}
}

void toolParameters::readValues(reading& read) const {
	schemaTypes::readLists(read.arguments, tool.parameters());
	for(const auto& [name, meant] : tool.whenTrue.fields()) {
		const Json& given = std::as_const(read.arguments)[name];
		if(given == Json(true) || given == Json("true")) read.arguments[name] = meant;
	}
	const copiedQuotes::reading bare = copiedQuotes::unquoted(tool.parameters(), read.arguments);
	read.arguments = bare.values;
	givenValue::append(read.notes, bare.notes);
	if(!takesAnyName()) dropFalseTexts(tool, read.arguments);
	std::string problem = schemaTypes::readScalars(read.arguments, withoutModes(tool, read.arguments));
	if(problem.empty()) problem = schemaTypes::unknownChoice(read.arguments, tool.parameters());
	// Such a tool knows better what a value was meant as: a map of files under a switch, say.
	if(!takesAnyName()) read.problem = problem;
}

// As ft_batch does, whose parameters are the files.
bool toolParameters::takesAnyName() const {
	return tool.inputSchema.has("additionalProperties");
}

toolParameters::reading toolParameters::stepCall(const Json& arguments) const {
	reading read = named(arguments);
	if(read.unknown.empty()) return read;
	std::string pronoun = "it";
	if(read.unknown.size() > 1) pronoun = "them";
	read.notes.push_back(takesNo(read.unknown) + ", so the step ran without " + pronoun
		+ "; its parameters are " + listed());
	return read;
}

Strings toolParameters::unknownIn(const Json& arguments) const {
	if(takesAnyName() || !tool.inputSchema.has("properties")) return {};
	Strings unknown;
	for(const std::string& name : givenValue::keys(arguments)) {
		if(name != SHARED && !tool.takes(name)) unknown.push_back(name);
	}
	return unknown;
}

std::string toolParameters::refusal(const Strings& unknown) const {
	std::string refused = takesNo(unknown) + ", so nothing ran; its parameters are " + listed();
	if(text::isOneOf(SAVED_OUTPUT, unknown)) refused += savedOutputHelp();
	return refused;
}

std::string toolParameters::failureHelp(const std::string& message, const Strings& unknown) const {
	if(!unknown.empty()) return takesNo(unknown) + "; its parameters are " + listed();
	// "paths is required", "file or code is required".
	if(!regex::matches(R"re(~\bis required\b~)re", message)) return "";
	return tool.name + "'s parameters are " + listed();
}

std::string toolParameters::withoutUsage(const std::string& message) const {
	const std::optional<regex::match> usage = regex::first(USAGE, message);
	if(!usage) return message;
	std::string reason = tool.name + " cannot run with these parameters alone";
	if(usage->has(1)) reason = tool.name + ": " + (*usage)[1];
	return reason + "; its parameters are " + listed();
}

std::string toolParameters::takesNo(const Strings& unknown) const {
	return tool.name + " takes no " + text::join(", ", unknown);
}

// "paths*, depth, sort (* required)": the schema's names in its order, base left out.
std::string toolParameters::listed() const {
	const Strings required = tool.inputSchema["required"].texts();
	const std::string mark(1, REQUIRED_MARK);
	Strings names;
	bool marksAny = false;
	for(std::string name : givenValue::keys(tool.parameters())) {
		if(name == SHARED) continue;
		if(text::isOneOf(name, required)) {
			name += mark;
			marksAny = true;
		}
		names.push_back(name);
	}
	std::string listed = text::join(", ", names);
	if(marksAny) listed += " (" + mark + " required)";
	return listed;
}
