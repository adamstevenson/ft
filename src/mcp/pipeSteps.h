#pragma once
#include "json.h"
#include "mcpTool.h"
#include "text.h"

#include <map>
#include <string>
#include <vector>

// One checked step of an ft_pipe call.
struct pipeStep {
	enum class intake { none, text, files };

	std::size_t index = 0;
	// The tool, and its name as the reply gives it, without the ft_ prefix.
	const mcpTool* tool = nullptr;
	std::string name;
	// The step's own arguments, less the pipe's keys.
	Json arguments;
	// How it reads the output before it, or the saved one it names; none starts a segment.
	intake pipe = intake::none;
	// The saved output it reads and the name its own is saved under; '' for none.
	std::string from;
	std::string as;
	// The name the step before saves its output under, '' for none.
	std::string before;
	// How its input was read, when not as written: a stdin that named a saved output, a pipe with nothing before it.
	std::string inputReading;

	// "steps[2]"
	std::string label() const { return "steps[" + std::to_string(index) + "]"; }
	// "steps[2] (grep)"
	std::string namedLabel() const { return label() + " (" + name + ")"; }
	// The first of these parameters its tool takes, '' when it takes none of them.
	std::string slotAmong(const Strings& parameters) const;
	// Whether a value is a placeholder for the very output the step is piped, so that nothing is lost without it.
	bool standsForInput(const Json& value) const;

	// Where piped text goes, the first the tool has: standard input, else a file.
	static const Strings TEXT_SLOTS;
	// The list that takes every piped path; a tool with only 'file' is called once per path.
	static const Strings LIST_SLOTS;
};

// The failures of one call's steps, each long sentence said in full once.
class stepFailures {
public:
	// "steps[3] (exec): failed as steps[0] (exec) did" for one that an earlier step has said.
	std::string saidOnce(const std::string& failure);

private:
	// What each failure said, less its step's label, and the first step that said it.
	std::map<std::string, std::string> firstToSay;
};

// The steps of an ft_pipe call, every one checked before any runs, and every one that cannot run named at once.
class pipeSteps {
public:
	static std::vector<pipeStep> in(const Json& arguments, const toolTable& tools);
};
