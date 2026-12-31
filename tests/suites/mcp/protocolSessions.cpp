// ft-mcp as a server over stdio: how a session starts, answers and ends, and which programs its tools come from.
#include "files.h"
#include "mcpSuite.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <algorithm>
#include <array>
#include <sys/socket.h>
#include <fcntl.h>
#include <unistd.h>

namespace {
	using mcpSuite::converse;
	using mcpSuite::session;
	using mcpSuite::stdioSession;

	bool holds(const Strings& names, const std::string& name) {
		return std::find(names.begin(), names.end(), name) != names.end();
	}

	Strings namesOf(const Json& tools) {
		Strings names;
		for(const Json& tool : tools.items()) names.push_back(tool["name"].text());
		return names;
	}

	// The names of the tools a server started with these variables lists.
	Strings toolsServedWith(const mcpSuite::variableChanges& changes) {
		return mcpClient({.environment = testEnvironment::with(changes)}).toolNames();
	}

	void servedPrograms(testCase& test) {
		const Json schema = test.ft({"schema"}).json();
		const Strings ownNames = namesOf(schema);
		Strings served = toolsServedWith({{"FTMCP_FT_BINARY", ""}});
		served.resize(std::min(served.size(), ownNames.size()));
		test.check("ftmcp serves the tools of the ft linked into it",
			!ownNames.empty() && served == ownNames, text::join(",", served));

		const Json stubTool = Json::object({{"name", "ft_stub"}, {"description", "a stub"}, {"command", "stub"},
			{"params", Json::list()}, {"inputSchema", Json::object({{"type", "object"}})}});
		test.write("ft", "#!/bin/sh\ncat <<'END'\n" + Json::list({stubTool}).plain() + "\nEND\n", 0755);
		const Strings stubbed = toolsServedWith({{"FTMCP_FT_BINARY", test.pathOf("ft")}});
		test.check("FTMCP_FT_BINARY still overrides the default",
			!stubbed.empty() && stubbed[0] == "ft_stub", text::join(",", stubbed));

		// ft_rs is served only where its relay exists, so no other machine is handed a tool that can only fail.
		test.check("ft_rs is not served without a relay",
			!holds(toolsServedWith({{"HOME", "/nonexistent"}, {"FTMCP_RS_BINARY", ""}}), "ft_rs"));
		test.check("ft_rs is served when its relay exists",
			holds(toolsServedWith({{"FTMCP_RS_BINARY", mcpSuite::relayStub()}}), "ft_rs"));
	}

	void basics(testCase& test) {
		std::map<long long, Json> replies = converse({{"tools/list"}});
		const Json started = replies[0]["result"];
		test.check("initialize answers", !started["serverInfo"].isNull());
		test.check("initialize tells the model to load the ft tools in ONE ToolSearch call",
			text::contains(started["instructions"].text(), "ONE ToolSearch"), started.plain());
		const Strings names = namesOf(replies[1]["result"]["tools"]);
		test.check("tools/list names ft_batch and ft_write", holds(names, "ft_batch") && holds(names, "ft_write"));
	}

	// The ids of the replies among some lines, "missing" for a line without one.
	Json idsOf(const std::vector<Json>& replies) {
		Json ids = Json::list();
		for(const Json& reply : replies) {
			if(reply.has("id")) {
				ids.push(reply["id"]);
			} else {
				ids.push("missing");
			}
		}
		return ids;
	}

	void wholeSession(testCase& test) {
		const Json written = Json::object({{"file", test.pathOf("s.txt")}, {"content", "over stdio\n"}});
		const session answered = stdioSession({
			mcpClient::line(1, "initialize", Json::object({{"protocolVersion", "2025-06-18"}})),
			Json::object({{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}).plain(),
			mcpClient::line(2, "tools/list"),
			"",
			mcpSuite::callLine(3, "ft_write", written),
			mcpClient::line(4, "ping"),
			mcpClient::line(5, "no/such/method"),
			"not json",
		});
		std::vector<Json> replies;
		for(const std::string& line : answered.lines) replies.push_back(Json::parse(line).value);
		const bool isAllJson = std::none_of(replies.begin(), replies.end(), [](const Json& reply) { return reply.isNull(); });
		// A call is answered when it is ready, so its reply may come after those to the lines behind it.
		const auto replyTo = [&replies](const Json& id) {
			for(const Json& reply : replies) {
				if(reply.has("id") && reply["id"] == id) return reply;
			}
			return Json();
		};
		const std::vector<Json> asked = {1, 2, 3, 4, 5, nullptr};
		const bool areAllAnswered = std::all_of(asked.begin(), asked.end(),
			[&replyTo](const Json& id) { return !replyTo(id).isNull(); });
		test.check("stdio exits cleanly when stdin closes", answered.exit == 0, answered.errors);
		test.check("stdio stdout carries only JSON-RPC lines", isAllJson, text::join(" | ", answered.lines));
		test.check("stdio answers each request once; a notification or blank line gets nothing",
			areAllAnswered && replies.size() == asked.size(), idsOf(replies).plain());
		const Json started = replyTo(1)["result"];
		test.check("stdio initialize answers as ftmcp in the requested protocol",
			started["protocolVersion"] == "2025-06-18" && started["serverInfo"]["name"] == "ftmcp", started.plain());
		test.check("stdio initialize carries the same instructions",
			text::contains(started["instructions"].text(), "ONE ToolSearch"));
		const Strings names = namesOf(replyTo(2)["result"]["tools"]);
		const Strings namesElsewhere = namesOf(converse({{"tools/list"}})[1]["result"]["tools"]);
		test.check("every session is served the same tools in the same order", !names.empty() && names == namesElsewhere,
			text::join(",", names));
		const mcpClient::reply writing = mcpSuite::toolReply(replyTo(3));
		test.check("stdio ft_write writes the file", !writing.isError && test.read("s.txt") == "over stdio\n", writing.text);
		test.check("stdio ping answers", !replyTo(4)["result"].isNull());
		test.same("stdio unknown method is a method-not-found error", replyTo(5)["error"]["code"], -32601);
		test.same("stdio unparseable line is a parse error", replyTo(nullptr)["error"]["code"], -32700);
	}

	Json versionFor(const Json& asked) {
		const std::string line = mcpClient::line(1, "initialize", Json::object({{"protocolVersion", asked}}));
		return mcpSuite::stdioSession({line}).message(0)["result"]["protocolVersion"];
	}

	void protocolVersions(testCase& test) {
		for(const std::string spoken : {"2024-11-05", "2025-03-26", "2025-06-18", "2025-11-25"}) {
			test.same("initialize agrees to " + spoken, versionFor(spoken), spoken);
		}
		for(const Json& other : {Json("2099-01-01"), Json("latest"), Json(7)}) {
			test.same("and answers one it does not speak with the newest it does", versionFor(other), "2025-11-25");
		}
	}

	// Claude Code runs on Node, which hands a child its stdin as a socket.
	void idleSocket(testCase& test) {
		constexpr double QUIET_SECONDS = 2;
		std::array<int, 2> ends = {-1, -1};
		if(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends.data()) != 0) test.stop("no socket pair");
		test.write("answers.txt", "");
		const int answers = ::open(test.pathOf("answers.txt").c_str(), O_WRONLY | O_APPEND | O_CLOEXEC);
		startOptions options = mcpSuite::serverOptions();
		options.keepsErrors = true;
		options.descriptors = {{STDIN_FILENO, ends[1]}, {STDOUT_FILENO, answers}};
		startedProgram server({builtPrograms::path("ft-mcp")}, options);
		::close(ends[1]);
		::close(answers);

		const auto send = [&ends](const std::string& line) {
			return ::send(ends[0], line.data(), line.size(), MSG_NOSIGNAL) > 0;
		};
		send(mcpClient::line(1, "ping") + "\n");
		wallClock::sleep(QUIET_SECONDS);
		send(mcpClient::line(2, "ping") + "\n");
		// A shutdown ends the write side for every holder of this end, the server among them if it inherited it.
		::shutdown(ends[0], SHUT_WR);
		::close(ends[0]);
		const int exit = server.ending(15).exit;

		std::vector<Json> replies;
		for(const std::string& line : text::split("\n", text::trim(test.read("answers.txt")))) {
			replies.push_back(Json::parse(line).value);
		}
		test.same("stdio keeps serving after an idle socket timeout", idsOf(replies), Json::list({1, 2}));
		test.check("stdio exits cleanly when stdin closes after an idle spell", exit == 0, server.errors());
	}

	// A reply that cannot be encoded would leave a client waiting on that id forever, so text that is not UTF-8 (a
	// Latin-1 file) is substituted.
	void latinText(testCase& test) {
		test.write("latin1.txt", "caf\xE9 au lait\n");
		const session answered = stdioSession(
			{mcpSuite::callLine(1, "ft_show", Json::object({{"file", test.pathOf("latin1.txt")}}))});
		test.check("stdio answers a read of a non-UTF-8 file",
			answered.reply(0).says("au lait"), text::join("\n", answered.lines));
	}

	const testGroup GROUP("mcp", {{"tools of the ft it serves", servedPrograms}, {"initialize and tools/list", basics},
		{"versions of the protocol", protocolVersions}, {"a whole session", wholeSession},
		{"a socket that stays quiet", idleSocket}, {"text that is not UTF-8", latinText}});
}
