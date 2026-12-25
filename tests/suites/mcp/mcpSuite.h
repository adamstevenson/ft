#pragma once
#include "mcpClient.h"
#include "testCase.h"

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The servers of the mcp suite. Each has a stand-in for the relay of ft_rs, keeps ft's state in stateHome() and has
// jobFolder() as its CLAUDE_JOB_DIR, both of the test's own. A folder of '' is the current one.
namespace mcpSuite {
	using variableChanges = std::vector<std::pair<std::string, std::optional<std::string>>>;

	// Where ft_job, ft_tail and ft_snapshot keep things.
	std::string stateHome();
	// ft_tmp makes its files in tmp/ of this folder.
	std::string jobFolder();
	// A script that prints "relayed: <command>", after five seconds for the command SLEEPY.
	std::string relayStub();
	// The environment of these servers, for an mcpClient that takes several calls: mcpClient server(serverOptions());
	startOptions serverOptions(const std::string& folder = "", const variableChanges& changes = {});

	// One call in a server of its own, so no call before it adds advice to its reply.
	mcpClient::reply callTool(const std::string& tool, const Json& arguments, const std::string& folder = "");
	// callTool("ft_pipe") with these steps, a list, and this base unless it is ''.
	mcpClient::reply callPipe(const Json& steps, const std::string& base = "");

	// All a server wrote for some lines on its stdin, which is closed after them.
	struct session {
		Strings lines;
		std::string errors;
		int exit = -1;

		// The message of a line, null for one that is not there.
		Json message(std::size_t index) const;
		mcpClient::reply reply(std::size_t index) const;
	};
	session stdioSession(const Strings& lines, const std::string& folder = "");

	struct rpcRequest {
		std::string method;
		Json params = Json::object();
	};
	// The replies by id of one server to initialize, which is id 0, and to each request, which take the next ids.
	std::map<long long, Json> converse(const std::vector<rpcRequest>& requests);
	// The request of a tool call as a line for stdioSession().
	std::string callLine(const Json& id, const std::string& tool, const Json& arguments);
	// What a tool answered in the message of a reply; '' and an error for a message without a result.
	mcpClient::reply toolReply(const Json& message);

	// What a tool printed below its verdict, the first line of every reply.
	std::string afterVerdict(const std::string& text);
	// What the last step of a pipe printed: the reply less its segment labels, the verdict lines of the steps that fed
	// another and the notes, so a check on what a step handed on is not misled by what the reply says about that step.
	std::string lastStepText(const std::string& text);

	// The path of a new repository of one commit, its one file being cart.php.
	std::string committedRepository(testCase& test, const std::string& cart);
}
