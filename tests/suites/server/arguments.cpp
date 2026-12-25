// What a call is given: arguments of the wrong kind, requests that can hardly be read, and advice on calls alike.
#include "files.h"
#include "serverChecks.h"

using serverChecks::atHome;
using serverChecks::programCall;

namespace {
	void wrongKinds(testCase& test) {
		test.write("two.txt", "one\ntwo\n");
		mcpClient server(atHome(test));
		const std::vector<std::pair<std::string, Json>> contents = {
			{"a list", Json::list({Json::object({{"id", 1}}), Json::object({{"id", 2}})})},
			{"an object", Json::object({{"name", "x"}})}};
		for(const auto& [kind, content] : contents) {
			const mcpClient::reply answer = server.call("ft_write",
				Json::object({{"file", "rows.jsonl"}, {"content", content}}));
			test.check(kind + " is no content",
				answer.text == "content must be text" && !files::isFile("rows.jsonl"), answer.text);
		}
		test.same("nor is a list inside a list of texts one of them", server.call("ft_grep",
			Json::object({{"files", "two.txt"}, {"matches", Json::list({"one", Json::list({"two"})})}})).text,
			"matches[1] must be text");
		const mcpClient::reply both = server.call("ft_grep",
			Json::object({{"files", "two.txt"}, {"matches", Json::list({"two"})}, {"pattern", "one"}}));
		test.check("a pattern beside matches is still one of them", both.says("1:one") && both.says("2:two"), both.text);
		test.same("a list is no text", server.call("ft_run", Json::object({{"code", Json::list({"echo 1;"})}})).text,
			"code must be text");
		const mcpClient::reply root = server.call("ft_run",
			Json::object({{"base", "/"}, {"file", text::trimLeft(test.pathOf("none.php"), "/")}}));
		test.check("base / works", !root.says("relative file needs base"), root.text);
		for(const auto& [name, tooLarge] : std::vector<std::pair<std::string, double>>{{"end", 1e30}, {"last", 1e19}}) {
			const mcpClient::reply answer = server.call("ft_show", Json::object({{"file", "two.txt"}, {name, tooLarge}}));
			test.check(name + " past the largest whole number reads to the end", answer.says("1:one\n2:two"), answer.text);
		}
	}

	Json listedWith(mcpClient& server, const Json& arguments) {
		return server.exchange(mcpClient::line("given", "tools/call",
			Json::object({{"name", "ft_ls"}, {"arguments", arguments}})))["result"];
	}

	std::string textOf(const Json& result) {
		if(result["content"].size() == 0) return "";
		return result["content"].at(0)["text"].text();
	}

	void argumentsAsText(testCase& test) {
		test.write("two.txt", "one\ntwo\n");
		mcpClient server(atHome(test));
		const Json refused = listedWith(server, "abc");
		test.check("arguments that are no object are refused", refused["isError"] == Json(true)
			&& text::contains(textOf(refused), "arguments must be an object of the tool's parameters, not \"abc\""),
			refused.plain());
		const std::string read = textOf(listedWith(server, R"({"paths":["two.txt"]})"));
		test.check("those sent as the text of one are read", text::contains(read, "two.txt"), read);
	}

	// The advice on a call has to know what the call read, whichever way its list came.
	void listsAsText(testCase& test) {
		for(const std::string folder : {"old", "new"}) {
			for(const std::string name : {"/a", "/b"}) test.write(folder + name, folder);
		}
		mcpClient server(atHome(test));
		const Json listings = Json::list({Json::object({{"tool", "ls"}, {"paths", "old"}}),
			Json::object({{"tool", "ls"}, {"paths", "new"}})});
		const mcpClient::reply listed = server.call("ft_pipe", Json::object({{"steps", listings.plain()}}));
		test.check("two folders listed by steps sent as text are seen to be two versions",
			listed.says("hold 2 files under the same names"), listed.text);

		const Json read = Json::object({{"file", "app.log"}});
		const std::vector<std::pair<std::string, Json>> forms = {{"a list as text", Json::list({read}).plain()},
			{"one read alone", read}};
		for(const auto& [form, reads] : forms) {
			mcpClient reader(atHome(test));
			test.write("app.log", "one\n");
			reader.call("ft_show", Json::object({{"reads", reads}}));
			test.write("app.log", "one\ntwo\n");
			const mcpClient::reply again = reader.call("ft_show", Json::object({{"reads", reads}}));
			test.check("a file polled by reads that come as " + form + " is seen to be polled",
				again.says("this file's end was read"), again.text);
		}
	}

	// A search whose pattern is spelled as it stands in the request.
	std::string searchFor(const std::string& pattern) {
		return R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"ft_grep","arguments":)"
			R"({"files":["two.txt"],"pattern":")" + pattern + "\"}}}";
	}

	void requestsHardToRead(testCase& test) {
		test.write("two.txt", "one\ntwo\n");
		mcpClient server(atHome(test));
		const Json half = server.exchange(searchFor(R"(\ud83d|two)"));
		test.check("half a character pair does not cost a call its answer",
			half["id"] == Json(7) && text::contains(textOf(half["result"]), "2:two"), half.plain());
		test.write("two.txt", "one\ntwo\n\\ud83d\uFFFD\n");
		const Json escaped = server.exchange(searchFor(R"(\\\\ud83d\ud83d)"));
		test.check("and a backslash before the letters of one is no part of it",
			text::contains(textOf(escaped["result"]), "3:"), escaped.plain());
		const Json broken = server.exchange(searchFor(R"(broken\q)"));
		test.check("a request that cannot be read is answered under its own id, with the reason",
			broken["id"] == Json(7) && broken["error"]["code"] == Json(-32700)
				&& broken["error"]["message"].text().size() > std::string_view("parse error: ").size(), broken.plain());
		const Json unclear = server.exchange(R"({"params":{"id":3},"id":8,"method":"\q"})");
		test.check("and under none when two could be it", unclear.has("id") && unclear["id"].isNull(), unclear.plain());
	}

	void limitsAndAdvice(testCase& test) {
		mcpClient server(atHome(test));
		const Json waiting = Json::object({{"tool", "wait"}, {"file", "never"}, {"timeout", 50}});
		const double took = server.timed("ft_retry", Json::object({{"step", waiting}, {"timeout", 1}})).second;
		test.check("a retry cuts the timeout of any step", took < 20, std::to_string(took));

		mcpClient::reply last;
		for(const std::string& folder : Strings{"many/d1", "many/d2", "many/d3"}) {
			test.makeFolder(folder);
			last = server.call("ft_exec", Json::object({{"command", "date"}, {"base", test.pathOf(folder)}}));
		}
		test.check("advice on calls that differ in base says so", last.says("\"base\":\"{item}\""), last.text);
		const mcpClient::reply hard = server.call("ft_exec", programCall("python3",
			{"-c", "print(\"" + text::repeat("a", 40) + "!\")"}).with(Json::object({{"filter", "(a+)+$"}})));
		test.check("a filter that gives up says so", hard.says("1 line could not be checked"), hard.text);
		const mcpClient::reply folder = server.call("ft_wait", Json::object({{"line", "x"}, {"in", "many"}, {"timeout", 1}}));
		test.check("ft_wait refuses a folder to read lines from", folder.says("is a folder"), folder.text);
	}

	const testGroup GROUP("server", {{"arguments of the wrong kind", wrongKinds},
		{"arguments as text", argumentsAsText}, {"lists as text", listsAsText},
		{"requests hard to read", requestsHardToRead},
		{"limits of steps and advice", limitsAndAdvice}});
}
