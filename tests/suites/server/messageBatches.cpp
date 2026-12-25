// Several messages in one line, as a client of the protocol version 2025-03-26 may send them.
#include "files.h"
#include "serverChecks.h"
#include "wallClock.h"

namespace {
	constexpr int INVALID_REQUEST = -32600;

	std::string callOf(int id, const std::string& tool, const Json& arguments) {
		return mcpClient::line(id, "tools/call", Json::object({{"name", tool}, {"arguments", arguments}}));
	}

	std::string batchOf(const Strings& messages) {
		return "[" + text::join(",", messages) + "]";
	}

	void eachIsAnswered(testCase& test) {
		mcpClient server(serverChecks::atHome(test));
		server.write(batchOf({mcpClient::line(1, "ping"), R"({"jsonrpc":"2.0","method":"notifications/initialized"})",
			"7", mcpClient::line(2, "tools/list")}));
		test.same("the first request of a batch is answered", server.nextReply()["id"], 1);
		const Json refused = server.nextReply();
		test.check("what is no message in it is refused", refused["id"].isNull()
			&& refused["error"]["code"] == Json(INVALID_REQUEST), refused.plain());
		const Json listed = server.nextReply();
		test.check("and the last request is answered", listed["id"] == Json(2) && listed["result"]["tools"].size() > 0,
			listed.plain());
	}

	void takenBackInside(testCase& test) {
		mcpClient server(serverChecks::atHome(test));
		const Json slow = serverChecks::programCall("python3", {"-c", "import time; time.sleep(1)"});
		const Json written = Json::object({{"file", "queued.txt"}, {"content", "x"}});
		server.write(batchOf({callOf(1, "ft_exec", slow), callOf(2, "ft_write", written),
			R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":2}})",
			mcpClient::line(3, "tools/list")}));
		test.same("a batch runs its calls in turn", server.nextReply()["id"], 1);
		test.same("and one that it takes back itself gets no reply", server.nextReply()["id"], 3);
		test.check("nor does it run", !files::isFile("queued.txt"));
	}

	void noMessage(testCase& test) {
		mcpClient server(serverChecks::atHome(test));
		for(const std::string line : {"[]", "7", "\"ping\""}) {
			const Json refused = server.exchange(line);
			test.check(line + " is JSON but no request", refused["id"].isNull()
				&& refused["error"]["code"] == Json(INVALID_REQUEST), refused.plain());
		}
	}

	const testGroup GROUP("server", {{"a batch of messages", eachIsAnswered},
		{"a batch that takes back one of its calls", takenBackInside}, {"JSON that is no message", noMessage}});
}
