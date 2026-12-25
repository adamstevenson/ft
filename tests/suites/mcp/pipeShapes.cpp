// ft_pipe given one step that is not in a list, and what it says of a step that printed nothing.
#include "basedCalls.h"

namespace {
	using basedCalls::callInBase;
	using basedCalls::pipeInBase;
	using basedCalls::step;
	using reply = mcpClient::reply;

	void loneStep(testCase& test) {
		test.write("a.txt", "one\n");
		reply run = callInBase("ft_pipe", {{"steps", step("show", {{"file", "a.txt"}})}});
		test.check("one step given as an object is run", !run.isError && run.says("1:one"), run.text);
		run = callInBase("ft_pipe", {{"steps", step("show", {{"file", "a.txt"}}).plain()}});
		test.check("and so is the same as JSON text", !run.isError && run.says("1:one"), run.text);
		run = callInBase("ft_pipe", {{"steps", Json::object({{"name", "show"}, {"files", Json::list({"a.txt"})}})}});
		test.check("an object that is no step is told what steps are",
			run.isError && run.says("steps must be a non-empty list of {tool"), run.text);
		run = callInBase("ft_pipe", {{"steps", Json::object({{"0", step("show", {{"file", "a.txt"}})}})}});
		test.check("an object of steps is still run", !run.isError && run.says("1:one"), run.text);
	}

	void emptyOutputs(testCase& test) {
		reply run = pipeInBase({step("exec", {{"command", "sort"}, {"stdin", ""}, {"as", "none"}}),
			step("exec", {{"from", "none"}, {"command", "sort"}})});
		test.check("an empty output saved, and read, is 0 lines",
			run.says("(saved as none: 0 lines;") && run.says("# exec sort < none — 0 lines in"), run.text);
		run = pipeInBase({step("exec", {{"command", "sort"}, {"stdin", ""}}),
			step("exec", {{"pipe", "text"}, {"command", "sort"}})});
		test.check("and so is an empty output piped", run.says("| exec sort — 0 lines in"), run.text);
		run = pipeInBase({step("exec", {{"command", "sort"}, {"stdin", "\n"}}),
			step("exec", {{"pipe", "text"}, {"command", "sort"}})});
		test.check("a line break alone is a line", run.says("| exec sort — 1 line in"), run.text);
	}

	const testGroup GROUP("mcp", {{"one step without a list", loneStep}, {"outputs that are empty", emptyOutputs}});
}
