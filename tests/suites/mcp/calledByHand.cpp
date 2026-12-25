// ft-mcp as a person calls it, and what a model is told when it calls a tool as a command line would.
#include "mcpSuite.h"
#include "programAnswer.h"
#include "programVersion.h"

namespace {
	using mcpSuite::callTool;
	using reply = mcpClient::reply;

	programAnswer called(const Strings& arguments) {
		Strings command = {builtPrograms::path("ft-mcp")};
		command.insert(command.end(), arguments.begin(), arguments.end());
		return programAnswer::of(command);
	}

	void byAPerson(testCase& test) {
		const programAnswer version = called({"--version"});
		test.check("--version prints the version and ends", version.exit == 0
			&& version.output == "ft-mcp " + programVersion::text() + "\n", version.all());
		for(const std::string asked : {"--help", "-h", "help"}) {
			const programAnswer help = called({asked});
			test.check(asked + " says how it is registered", help.exit == 0
				&& help.says("claude mcp add --scope user ftmcp -- ") && help.says("ft tools"), help.all());
		}
		const programAnswer unknown = called({"--port", "80"});
		test.check("another argument is refused", unknown.exit == 1 && unknown.output.empty()
			&& unknown.complains("there is no option '--port'"), unknown.all());
		const programAnswer silent = called({});
		test.check("with no client it ends and says nothing", silent.exit == 0 && silent.all().empty(), silent.all());
	}

	// The usage line of the command would show a model flags it cannot give.
	void withoutUsageLines(testCase& test) {
		const std::vector<std::pair<std::string, Json>> calls = {
			{"ft_diff", Json::object({{"file", test.pathOf("a.txt")}})}, {"ft_link", Json::object()},
			{"ft_kill", Json::object()}, {"ft_service", Json::object()}, {"ft_dns", Json::object({{"name", ""}})}};
		test.write("a.txt", "one\n");
		for(const auto& [tool, arguments] : calls) {
			const reply run = callTool(tool, arguments);
			test.check(tool + " with too little names its parameters and no usage line", run.isError
				&& run.says("its parameters are ") && !run.says("usage:") && !run.says(" --"), run.text);
		}
		const reply step = mcpSuite::callPipe(Json::list({Json::object({{"tool", "link"}})}));
		test.check("so does a step", step.isError && step.says("its parameters are ") && !step.says("usage:"), step.text);
	}

	void refusedEdits(testCase& test) {
		test.write("a.txt", "one\none\n");
		const auto edited = [](const std::string& file) {
			return callTool("ft_batch", Json::object({{file, Json::list({Json::object({{"op", "replace"},
				{"anchor", "one"}, {"with", "two"}})})}}));
		};
		const reply ambiguous = edited(test.pathOf("a.txt"));
		test.check("an anchor found twice is answered in the words of the tool", ambiguous.isError
			&& ambiguous.says("pin it with hint=") && !ambiguous.says("@<line>"), ambiguous.text);
		test.makeFolder("src");
		const reply folder = edited(test.pathOf("src"));
		test.check("a folder is named as one", folder.isError && folder.says("this is a folder, and a file is needed"),
			folder.text);
	}

	const testGroup GROUP("mcp", {{"ft-mcp called by a person", byAPerson},
		{"no usage lines for a model", withoutUsageLines}, {"edits refused in the tool's words", refusedEdits}});
}
