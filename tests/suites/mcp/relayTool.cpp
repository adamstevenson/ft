// ft_rs: a remote command relayed through the program FTMCP_RS_BINARY names, here a stub that echoes it.
#include "mcpCalls.h"

namespace {
	mcpClient::reply relayed(const Json::Object& arguments) {
		return mcpSuite::callTool("ft_rs", arguments);
	}

	void relaying(testCase& test) {
		const std::string folder = test.folder();
		mcpClient::reply run = relayed({{"command", "uptime"}, {"dir", folder}});
		test.check("ft_rs relays a command and reports its exit code",
			!run.isError && text::startsWith(run.text, "exit 0") && run.says("relayed: uptime"), run.text);
		run = relayed({{"command", "uptime"}, {"dir", folder}, {"timeout", 100}});
		test.check("ft_rs keeps the timeout asked for", run.says("timeout 100s)"), run.text);
		run = relayed({{"command", "uptime"}, {"dir", folder}});
		test.check("ft_rs defaults to a 300s timeout", run.says("timeout 300s)"), run.text);
	}

	void refusals(testCase& test) {
		const std::string folder = test.folder();
		mcpClient::reply run = relayed({{"dir", folder}});
		test.check("ft_rs refuses an empty command", run.isError && run.says("command is required"), run.text);
		run = relayed({{"command", "a\nb"}, {"dir", folder}});
		test.check("ft_rs refuses a multi-line command", run.isError && run.says("single line"), run.text);
		run = relayed({{"command", "x"}, {"dir", "relative"}});
		test.check("ft_rs needs an absolute dir", run.isError && run.says("ABSOLUTE"), run.text);
		run = relayed({{"command", "x"}, {"dir", folder + "/nope"}});
		test.check("ft_rs refuses a missing dir", run.isError && run.says("no such directory"), run.text);
	}

	void slowRelay(testCase& test) {
		const mcpClient::reply run = relayed({{"command", "SLEEPY"}, {"dir", test.folder()}, {"timeout", 1}});
		test.check("ft_rs kills a relay that outlives the timeout", !run.isError && run.says("KILLED"), run.text);
	}

	const testGroup GROUP("mcp", {{"ft_rs", relaying}, {"refusals of ft_rs", refusals}, {"a slow relay", slowRelay}});
}
