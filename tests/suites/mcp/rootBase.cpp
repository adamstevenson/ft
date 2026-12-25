// base="/" is a base like any other, for a server that was started in another folder.
#include "mcpSuite.h"

namespace {
	std::string folderOfTests(mcpClient& server, const Json& base) {
		const Json command = Json::list({"python3", "-c", "import os; print('works in <' + os.getcwd() + '>')"});
		return server.call("ft_test", Json::object({{"command", command}}).with(base)).text;
	}

	void rootAsBase(testCase& test) {
		const std::string repository = mcpSuite::committedRepository(test, "<?php\n");
		mcpClient server(mcpSuite::serverOptions(repository));
		const Json root = Json::object({{"base", "/"}});
		const mcpClient::reply status = server.call("ft_git_status", root);
		test.check("ft_git_status with base=\"/\" looks at / and not at the server's folder",
			!status.says(repository) && !status.says("no commits yet") && !status.says("on master"), status.text);
		const std::string there = folderOfTests(server, root);
		test.check("ft_test with base=\"/\" runs in /", text::contains(there, "works in </>"), there);
		const std::string here = folderOfTests(server, Json::object());
		test.check("and the next call without a base in the server's folder again",
			text::contains(here, "works in <" + repository + ">"), here);
	}

	const testGroup GROUP("mcp", {{"the root folder as base", rootAsBase}});
}
