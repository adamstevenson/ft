// Deeply nested input for ft's data commands, ft-mcp and ft-hook, each run with a small stack.
#include "fakeServers.h"
#include "mcpClient.h"
#include "smallStack.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	using smallStack::nested;

	constexpr long long LEVELS = 200000;
	// The deepest that a message or an HTTP body may be.
	constexpr long long MOST_MESSAGE_LEVELS = 512;

	std::string nestedObjects(const std::string& value, long long levels) {
		return nested("{\"a\":", value, "}", levels);
	}

	programAnswer ft(const Strings& arguments, const std::string& input = "") {
		return smallStack::ft(arguments, {.input = input});
	}

	void pathsInJson(testCase& test) {
		test.write("objects.json", nestedObjects("{\"z\":7}", LEVELS));
		test.write("arrays.json", nested("[", "{\"z\":7}", "]", LEVELS));
		for(const std::string file : {"objects.json", "arrays.json"}) {
			const programAnswer found = ft({"json", "--path", "..z", file});
			test.answers("..key finds a value below 200,000 levels of " + file, found, 0, "..z: 1 value");
			test.check("and shortens its path", found.all().size() < 2000 && text::contains(found.all(), " = 7"));
			test.answers("..key says that " + file + " has no such key", ft({"json", "--path", "..y", file}), 2,
				"no key \"y\" at any depth");
			test.answers("the shape goes 50 levels into " + file, ft({"json", "--depth", "50", file}), 0, file);
		}
		test.answers("a path gives a part of 200,000 levels", ft({"json", "--path", "a", "objects.json"}), 0,
			"a: object, 1 key");
		test.answers("values whose paths would take gigabytes are refused",
			ft({"json", "--path", "..a", "objects.json"}), 1, "over 512 MB");
		test.answers("a shape of more than 50 levels is refused", ft({"json", "--depth", "51", "objects.json"}), 1, "50");
	}

	void orderOfPaths(testCase& test) {
		test.write("tree.json", R"({"b":[{"a":1},[{"a":{"a":2}}]],"a":{"c":{"a":[3]}}})");
		test.answers("..key finds values in document order", ft({"json", "--path", "..a", "tree.json"}), 0,
			"b[0].a = 1\nb[1][0].a = {\"a\":2}\nb[1][0].a.a = 2\na = {\"c\":{\"a\":[3]}}\na.c.a = [3]\n");
	}

	void deeperJson(testCase& test) {
		const std::string objects = nestedObjects("1", LEVELS);
		test.write("objects.json", objects);
		test.answers("ft json gives the shape of JSON of any depth", ft({"json", "objects.json"}), 0, "object, 1 key");
		test.answers("valid JSON of any depth is written", ft({"write", "written.json"}, objects), 0, "written.json");
		test.check("as it was given", test.read("written.json") == objects + "\n");
		test.answers("JSON that ends too soon is refused", ft({"write", "open.json"}, text::repeat("[", LEVELS)), 1,
			"invalid JSON");
		test.write("records.jsonl", "{\"id\":1,\"deep\":" + objects + "}\n{\"id\":2,\"deep\":3}\n");
		const programAnswer rows = ft({"table", "--columns", "id", "records.jsonl"});
		test.answers("a table counts a record of any depth", rows, 0, "2 rows");
		test.check("and leaves no line out", !text::contains(rows.all(), "left out"), rows.all());
	}

	void codeInBrackets(testCase& test) {
		const std::string block = nested("a {\n", "needle\n", "}\n", LEVELS);
		for(const std::string file : {"deep.js", "deep.css", "deep.json", "deep.php"}) {
			test.write(file, block);
			test.answers("show finds the block of a line in " + file, ft({"show", "--around", "needle", file}), 0, "needle");
			test.answers("grep shows the block of a match in " + file, ft({"grep", "--block", "needle", file}), 0,
				"needle");
		}
		test.write("deep.html", nested("<div>\n", "needle\n", "</div>\n", LEVELS));
		test.answers("show finds the element of a line", ft({"show", "--around", "needle", "deep.html"}), 0, "needle");
		test.answers("outline reads it", ft({"outline", "deep.js"}), 2, "deep.js");
	}

	void bodyLaidOut(testCase& test) {
		const fakeServer server = fakeServer::web([](const webRequest& request) {
			webReply reply{.headers = {{"Content-Type", "application/json"}}};
			reply.body = nestedObjects("[1,2,3,4]", MOST_MESSAGE_LEVELS - 1);
			if(request.path == "/deeper") reply.body = nestedObjects("1", LEVELS);
			if(request.path == "/wide") reply.body = "{\"empty\":{},\"list\":[" + text::repeat("\"0123456789\",", 20) + "[]]}";
			return reply;
		});
		test.answers("a JSON body of 512 levels is laid out", ft({"http", "--max-body", "10000000", server.url() + "/"}), 0,
			"[ (4 items)\n");
		test.answers("a deeper one is said to be too deep and shown as it is", ft({"http", server.url() + "/deeper"}), 0,
			"nested too deep):\n{\"a\":{\"a\":");
		test.answers("a list is split over lines with its count", ft({"http", server.url() + "/wide"}), 0,
			"{\n    \"empty\": {},\n    \"list\": [ (21 items)\n        \"0123456789\",\n        \"0123456789\",\n");
	}

	// The edits of a file inside maps, which are given as JSON text inside JSON text: each of them may be 512 levels deep.
	std::string wrappedEdits(const std::string& file) {
		constexpr int TEXTS = 8;
		const Json edit = Json::object({{"op", "replace"}, {"anchor", "a"}, {"with", "    $a = 1;\n"}});
		std::string map = Json::object({{file, Json::list({edit})}}).plain();
		for(int text = 0; text < TEXTS; text++) map = Json(nestedObjects(map, MOST_MESSAGE_LEVELS - 5)).plain();
		return map;
	}

	void hookPayloads(testCase& test) {
		testEnvironment::set("HOME", test.folder());
		const Strings lint = smallStack::command("ft-hook", {"cleanCodeLint"});
		const std::string start = R"({"session_id":"deep","cwd":"/","tool_name":"mcp__ftmcp__ft_batch","tool_input":)";
		const std::string wrote = R"("{\"status\":\"success\",\"written\":[1]}")";
		const std::string response = nested("{\"content\":", wrote, "}", MOST_MESSAGE_LEVELS - 5);
		const std::string payload = start + "{\"edits\":" + wrappedEdits("/p/a.php") + "},\"tool_response\":" + response + "}";
		test.answers("a hook reads an edit inside thousands of maps",
			programAnswer::of(lint, {.input = payload}), 0, "a.php: indented with spaces");
		test.answers("a hook lets a deeper payload pass and says why",
			programAnswer::of(lint, {.input = start + nestedObjects("1", LEVELS) + "}"}), 0, "stdin holds no JSON object");
	}

	std::string callWith(int id, const std::string& tool, const std::string& arguments) {
		return "{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(id) + R"(,"method":"tools/call","params":{"name":")" + tool
			+ "\",\"arguments\":" + arguments + "}}";
	}

	void messages(testCase& test) {
		mcpClient client(smallStack::command("ft-mcp"), {});
		for(const std::string& deep : {nested("[", "", "]", LEVELS), nestedObjects("1", LEVELS)}) {
			const Json refusal = client.exchange(callWith(1, "ft_ls", deep));
			test.check("a message nested too deep is answered with an error",
				refusal["id"] == Json(1) && text::contains(refusal["error"]["message"].text(), "nested too deep"),
				refusal.plain());
		}
		const Json unfinished = client.exchange(text::repeat("[", LEVELS));
		test.check("so is one that is no JSON", !unfinished["error"].isNull(), unfinished.plain());
		test.check("and the server goes on", client.exchange(mcpClient::line(2, "ping"))["id"] == Json(2));
	}

	void argumentsOfTools(testCase& test) {
		test.write("a.txt", "x");
		mcpClient client(smallStack::command("ft-mcp"), {});
		const long long inner = MOST_MESSAGE_LEVELS - 10;
		const std::string step = R"({"tool":"ls","paths":["{item}"],"extra":)" + nestedObjects("\"{item}\"", inner) + "}";
		const std::string each = R"({"base":")" + test.folder() + R"(","items":["."],"step":)";
		const mcpClient::reply asGiven = client.call("ft_each", Json::parse(each + step + "}").value);
		test.check("ft_each fills in a step of 500 levels", asGiven.says("1 item: 1 ok"), asGiven.text);
		const mcpClient::reply asText = client.call("ft_each", Json::parse(each + Json(step).plain() + "}").value);
		test.check("and one given as JSON text", asText.says("1 item: 1 ok"), asText.text);
		const std::string within = R"({"tool":"each","items":["."],"step":)" + step + "}";
		const mcpClient::reply nestedStep = client.call("ft_each", Json::parse(each + within + "}").value);
		test.check("a step of ft_each cannot be another ft_each", nestedStep.isError && nestedStep.says("no ft_each step"),
			nestedStep.text);
	}

	const testGroup GROUP("deepInput", {{"paths in deep JSON", pathsInJson}, {"order of paths", orderOfPaths},
		{"JSON of any depth", deeperJson}, {"code in brackets", codeInBrackets}, {"HTTP bodies", bodyLaidOut},
		{"hook payloads", hookPayloads}, {"server messages", messages}, {"tool arguments", argumentsOfTools}});
}
