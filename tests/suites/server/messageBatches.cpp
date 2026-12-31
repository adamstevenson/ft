// Several messages in one line, as a client of the protocol version 2025-03-26 may send them.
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
		const serverChecks::endlessCalls calls(test);
		mcpClient server(calls.options());
		const Json written = Json::object({{"file", "edited.php"}, {"content", "<?php\n"}, {"force", true}});
		server.write(batchOf({callOf(1, "ft_batch", calls.edit()), callOf(2, "ft_write", written),
			R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":2}})",
			mcpClient::line(3, "tools/list")}));
		test.same("a request of a batch does not wait for the calls before it", server.nextReply()["id"], 3);
		if(!calls.comesToRun()) test.stop("the edit is not checked");
		server.write(R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":1}})");
		server.write(callOf(4, "ft_show", Json::object({{"file", "edited.php"}})));
		test.same("and a call that it takes back itself gets no reply", server.nextReply()["id"], 4);
		test.check("nor does it run", !calls.isEditMade());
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
