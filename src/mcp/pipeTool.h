#pragma once
#include "ftResult.h"
#include "json.h"
#include "mcpTool.h"
#include "text.h"

#include <string>

// ft_pipe: ft calls chained the way a shell chains commands, in one tool call. Steps run in order. A step with
// pipe="text" (or true) reads the previous step's output as content, the way | feeds stdin; a step with pipe="files"
// reads it as a list of files, the way xargs does; a step without pipe starts a new segment, as ; does in bash. Where
// the input goes is read from each tool's own parameters, so any tool with a stdin, file or file-list parameter chains
// with no code of its own here. Text piped to a tool that takes only files is read as the list of them. A tool whose
// spec declares a primary list (ft_http's urls, ft_reach's targets) takes piped text as that list instead, one item per
// non-empty line after the step's own items; without a line and an item of its own the tool is not called, as ft_kill
// would go by its pattern alone and ft_port list every port. The reply's verdict counts what the segments did; each
// segment prints a
// # label line naming its steps, the verdict of each step that fed another, then its last output; a step that finds
// nothing stops its segment with its own sentence saying so.
//
// A result that lists no files of its own has them read out of its data, never out of what is shown or of stderr: a name
// is looked for in the folder the program that printed it ran in, then under the reading step's base, and the lines that
// name nothing there are counted in a note.
//
// Every step's notes, a feeding step's included, end the reply, so a cap is reported, never counted.
//
// Named outputs, like a named pipe: as:"name" keeps a step's output for the rest of the call, and from:"name" lets any
// later step read it again, so an expensive run is made once and read several ways. A name no later step reads is only
// a label: that output is shown as any other is. A step's stdin that names a saved output reads it as from does, with a
// note saying so.
class pipeTool {
public:
	// The tools no step may name, less their ft_: the editors, whose hooks watch their own tool calls; the relay; and
	// the pipe itself.
	static const Strings NOT_STEPS;

	explicit pipeTool(toolTable tools) : tools(std::move(tools)) {}

	// Every step is checked before any runs, so a refused step costs nothing. A failed segment reports in its place: what
	// failed, then what the steps before it said, as those ran. The call fails only when every segment does.
	ftResult run(const Json& arguments) const;

	// Whether the tool is one of those. Of one that is not served there is nothing to refuse.
	static bool refuses(const std::string& stepName);
	// All of those that are served, for ft_pipe's description.
	static Strings refusedNames();
	// What a refused step is told.
	static std::string refusalOf(const std::string& stepName);
	// The parameter names of every tool of the table a step can name, for ft_pipe's description. A step's arguments are
	// written with no schema in front of the model, and a guessed name costs a whole request to correct.
	// "Parameters, * required; every tool also takes base and filter (no filter: ...): stat(paths*,detail) du(...) ...",
	// a parameter with a fixed set of values showing them, as action*=save|list|diff|restore|drop, and one easily
	// guessed wrong a remark.
	static std::string signaturesOf(const toolTable& tools);

private:
	toolTable tools;
};
