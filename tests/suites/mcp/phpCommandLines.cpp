// php given to ft_exec gets the arguments that php itself would get.
#include "basedCalls.h"

namespace {
	void dashesBeforeArguments(testCase& test) {
		if(process::find("php").empty()) return;
		const std::string code = "echo json_encode(array_slice($argv, 1));";
		test.write("shows.php", "<?php " + code + "\n");
		const std::vector<std::pair<Strings, std::string>> argumentsByCommand = {
			{{"php", "-r", code, "--", "x"}, R"(["x"])"},
			{{"php", "-r", code, "--", "--", "x"}, R"(["--","x"])"},
			{{"php", "-r", code, "x", "--"}, R"(["x","--"])"},
			{{"php", "shows.php", "--", "x"}, R"(["--","x"])"},
		};
		for(const auto& [command, printed] : argumentsByCommand) {
			const std::string itself = programAnswer::of(command).output;
			const mcpClient::reply run = basedCalls::callInBase("ft_exec", {{"command", command}});
			test.check("ft_exec hands on " + printed + " as php does",
				itself == printed && run.says("\n" + printed), run.text);
		}
	}

	const testGroup GROUP("mcp", {{"-- before the arguments of php", dashesBeforeArguments}});
}
