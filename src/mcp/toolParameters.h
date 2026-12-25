#pragma once
#include "json.h"
#include "mcpTool.h"
#include "text.h"

#include <string>

// The parameters one tool takes, told to a call that guessed them. A step names any ft tool, loaded or not, so a
// model writes its arguments without the schema in front of it. A common other name is read as the tool's own; a name
// the tool does not take is named in a note (a step) or refuses the call (a direct call); a step that failed for want
// of a parameter is answered with the tool's parameters. Either way the next call can get them right with no
// ToolSearch.
class toolParameters {
public:
	static constexpr char REQUIRED_MARK = '*';

	struct reading {
		Json arguments;
		// What was read otherwise or left out.
		Strings notes;
		// The names the tool does not take, which a step runs without.
		Strings unknown;
		// 'limit is a number, not "5m"' for a value of another type than its parameter's, with which the tool must not
		// run; '' for none. A step that still holds its {item} may have one for it.
		std::string problem;
	};

	explicit toolParameters(const mcpTool& tool) : tool(tool) {}

	// paths and files are one shared parameter under two names, read as the one the tool declares with no note, and one
	// path in such a list is read as file by a tool that takes a single file. A common other name for a parameter (algo
	// for algorithm) is read as the tool's own name, a flag named after a parameter's value (list=true on ft_archive)
	// is read as that value, a path given as true beside file (change=true on ft_wait) is read as file's, and a
	// parameter whose value the tool always applies (recursive=true on ft_find) is dropped: each as the tool's spec
	// declares it, with a note saying so. Then the values are read as the types the schema gives them (schemaTypes.h).
	reading named(const Json& arguments) const;
	// A step's arguments, its output filter already taken off, as the tool takes them.
	reading stepCall(const Json& arguments) const;
	// "ft_json takes no query, so nothing ran; its parameters are file*, path (* required)".
	std::string refusal(const Strings& unknown) const;
	// What a failed step's error is told after it: the tool's parameters, when the step gave a name the tool does not
	// take or the error says a parameter is required; '' when the error is about something else.
	std::string failureHelp(const std::string& message, const Strings& unknown) const;
	// A failed call's error. The command's usage, whose flags the caller does not have, gives way to the tool's
	// parameters and what the usage says beside the form of the call.
	std::string withoutUsage(const std::string& message) const;

private:
	const mcpTool& tool;

	void readOneFile(Json& arguments) const;
	void readSynonyms(reading& read) const;
	void readValueFlags(reading& read) const;
	void readFileFlags(reading& read) const;
	void dropCovered(reading& read) const;
	void readValues(reading& read) const;
	bool takesAnyName() const;
	Strings unknownIn(const Json& arguments) const;
	std::string takesNo(const Strings& unknown) const;
	std::string listed() const;
};
