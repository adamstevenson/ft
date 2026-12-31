// What belongs to one call stays with it, and what lasts for the session is told once: paths print relative to the base of
// their own step, and calls sent together, before the first is answered, earn an advice once between them.
#include "mcpCalls.h"
#include "testArchives.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::step;

	// The same names under two folders, each file holding its own path.
	void writeSides(testCase& test) {
		for(const std::string side : {"left", "right"}) {
			for(const std::string name : {"one.txt", "sub/two.txt"}) {
				test.write(side + "/" + name, "text of " + side + "/" + name + "\n");
			}
		}
	}

	const Json BOTH_FILES = Json::list({"one.txt", "sub/two.txt"});

	// Whether both files of both sides are there, each under its path in its side alone.
	bool holdsEachInItsBase(const std::string& text) {
		return text::countOf(text, "text of left/") == 2 && text::countOf(text, "text of right/") == 2
			&& text::countOf(text, "one.txt: lines 1-1 of 1") == 2 && text::countOf(text, "sub/two.txt: lines 1-1 of 1") == 2
			&& !text::contains(text, "left/one.txt: lines") && !text::contains(text, "right/one.txt: lines")
			&& !text::contains(text, "left/sub/two.txt: lines") && !text::contains(text, "right/sub/two.txt: lines");
	}

	void basesInAPipe(testCase& test) {
		writeSides(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({step("show", {{"base", test.pathOf("left")}, {"files", BOTH_FILES}}),
			step("show", {{"base", test.pathOf("right")}, {"files", BOTH_FILES}})});
		test.check("each show step of a pipe prints its files relative to its own base",
			!run.isError && holdsEachInItsBase(run.text), run.text);
		const Json reads = Json::list({Json::object({{"file", "one.txt"}}), Json::object({{"file", "sub/two.txt"}})});
		run = tools.pipe({step("show", {{"base", test.pathOf("left")}, {"files", BOTH_FILES}}),
			step("show", {{"base", test.pathOf("right")}, {"reads", reads}})});
		test.check("and so does one with reads", !run.isError && holdsEachInItsBase(run.text), run.text);
	}

	void basesOfEach(testCase& test) {
		writeSides(test);
		const Json sides = Json::list({test.pathOf("left"), test.pathOf("right")});
		const basedTools tools(test);
		// The row of an item ends with the first line of its answer, which names the file.
		mcpClient::reply run = tools.call("ft_each",
			{{"items", sides}, {"step", step("show", {{"base", "{item}"}, {"file", "sub/two.txt"}})}});
		test.check("ft_each over ft_show prints the file of each call relative to that call's base", !run.isError
			&& text::countOf(run.text, " sub/two.txt: lines 1-1 of 1") == 2 && !run.says("left/sub")
			&& !run.says("right/sub"), run.text);
		run = tools.pipe({step("each",
			{{"items", sides}, {"step", step("show", {{"base", "{item}"}, {"files", BOTH_FILES}})}}),
			step("grep", {{"pipe", "text"}, {"pattern", "text of"}})});
		test.check("and with several files it reads those of each base", !run.isError
			&& text::countOf(run.text, ":text of left/") == 2 && text::countOf(run.text, ":text of right/") == 2, run.text);
	}

	void filesOfAnEarlierCall(testCase& test) {
		test.write("app.log", "new\n");
		test.write("app.log.1", "older\n");
		test.write("app.log.2.gz", testArchives::gzip("oldest\n"));
		mcpClient server(basedTools(test).options());
		const Json both = Json::object({{"base", test.folder()}, {"files", Json::list({"app.log", "app.log.1"})}});
		mcpClient::reply run = server.call("ft_show", both);
		test.check("a rotation read by the same call is not named as left out",
			run.says("also holds app.log.2.gz") && !run.says("holds app.log.1"), run.text);
		run = server.call("ft_show", Json::object({{"base", test.folder()}, {"file", "app.log"}}));
		test.check("one that only an earlier call read is named", run.says("holds app.log.1, app.log.2.gz"), run.text);
	}

	// How many of the answers to these calls, all sent before the first is answered, hold the words.
	int answersWith(mcpClient& server, const std::vector<mcpCalls::toolCall>& calls, std::string_view words) {
		for(const mcpCalls::toolCall& call : calls) server.ask(call.tool, call.arguments);
		int holding = 0;
		for(std::size_t index = 0; index < calls.size(); index++) {
			if(server.answer().says(words)) holding++;
		}
		return holding;
	}

	// The two calls sent together give the note once between them, and sent again they do not repeat it.
	void toldOnce(testCase& test, const std::string& label, const mcpCalls::toolCall& first,
		const mcpCalls::toolCall& second, std::string_view words) {
		mcpClient server(basedTools(test).options());
		test.same(label + " is given once to two calls sent together", answersWith(server, {first, second}, words), 1);
		test.same(label + " is not given again later", answersWith(server, {first, second, first}, words), 0);
	}

	mcpCalls::toolCall callIn(const testCase& test, const std::string& tool, const Json::Object& arguments) {
		return {tool, Json::object({{"base", test.folder()}}).with(Json(arguments))};
	}

	void adviceOfASession(testCase& test) {
		writeSides(test);
		test.write("one.php", "<?php\nfunction one() {}\n");
		test.write("two.php", "<?php\nfunction two() {}\n");
		test.write("prices.v1.json", R"({"a":1,"b":2})");
		test.write("prices.v2.json", R"({"a":1})");
		for(int size = 1; size <= 20; size++) test.write("sized/s" + std::to_string(size), text::repeat("x", size));
		const auto listing = [&](const std::string& folder) {
			return callIn(test, "ft_ls", {{"paths", Json::list({folder})}, {"recursive", true}});
		};
		const auto reading = [&](const std::string& file) { return callIn(test, "ft_show", {{"file", file}}); };
		const auto mapping = [&](const std::string& file) {
			return callIn(test, "ft_show", {{"file", file}, {"map", true}});
		};
		toldOnce(test, "the comparison of two listed folders", listing("left"), listing("right"), "listed in this session");
		toldOnce(test, "the comparison of two versions", reading("prices.v1.json"), reading("prices.v2.json"),
			"is named alike but for a number");
		toldOnce(test, "the way from a map to the content", mapping("one.php"), mapping("two.php"),
			"map: declarations only");
		toldOnce(test, "the advice on a count by size", listing("sized"), listing("sized"), "near a limit");
	}

	void runsOfAProgram(testCase& test) {
		test.write("words.txt", "b\na\n");
		mcpClient server(basedTools(test).options());
		const mcpCalls::toolCall sorting = callIn(test, "ft_exec", {{"command", "sort"}, {"args", Json::list({"words.txt"})}});
		test.same("of two runs sent together one is the second",
			answersWith(server, {sorting, sorting}, "run 2 of sort words.txt in this session"), 1);
		test.same("and the next one is the third",
			answersWith(server, {sorting}, "run 3 of sort words.txt in this session"), 1);
	}

	const testGroup GROUP("mcp", {{"bases of the steps of a pipe", basesInAPipe}, {"bases of ft_each", basesOfEach},
		{"files of an earlier call", filesOfAnEarlierCall}, {"advice of a session", adviceOfASession},
		{"runs of a program sent together", runsOfAProgram}});
}
