// The command line made of a call: no value of it is dropped, taken apart or read as another one without a word, and a
// call that is refused has changed nothing.
#include "files.h"
#include "mcpCalls.h"

namespace {
	using mcpCalls::basedTools;
	using reply = mcpClient::reply;

	void falseForAText(testCase& test) {
		test.write("a.txt", "is true\n");
		test.write("b.txt", "is true\n");
		const basedTools tools(test);
		reply run = tools.call("ft_replace", {{"search", "true"}, {"replacement", false},
			{"files", Json::list({"a.txt", "b.txt"})}});
		test.check("false is no replacement, and the first file does not become one", run.isError
			&& run.text == "replacement must be a string" && test.read("a.txt") == "is true\n"
			&& test.read("b.txt") == "is true\n", run.text + " | " + test.read("b.txt"));
		run = tools.call("ft_chmod", {{"mode", false}, {"paths", Json::list({"a.txt"})}});
		test.check("nor is it a mode", run.isError && run.text == "mode must be a string", run.text);
		run = tools.call("ft_rm", {{"file", false}, {"files", Json::list({"a.txt"})}});
		test.check("a path that may be left out is left out by false", !run.isError && !files::exists("a.txt")
			&& files::exists("b.txt"), run.text);
		test.makeLink("b.txt", "alias");
		run = tools.call("ft_link", {{"broken", false}, {"paths", Json::list({"alias"})}});
		test.check("and so is a mode of the call", !run.isError && run.says("alias") && !run.says("broken link"), run.text);
	}

	void namesWithBlanks(testCase& test) {
		const std::string content = "kept\n";
		test.write("build", content);
		test.write("log", content);
		test.makeFolder("into");
		const basedTools tools(test);
		const Json both = Json::list({"build log"});
		const std::vector<mcpCalls::toolCall> calls = {
			{"ft_rm", Json::object({{"files", both}})},
			{"ft_mv", Json::object({{"from", both}, {"to", "into"}})},
			{"ft_cp", Json::object({{"from", "build log"}, {"to", "into"}})},
			{"ft_chmod", Json::object({{"mode", "600"}, {"paths", both}})},
			{"ft_replace", Json::object({{"search", "kept"}, {"replacement", "lost"}, {"files", both}})},
			{"ft_archive", Json::object({{"action", "create"}, {"archive", "into/both.tar"}, {"paths", both}})},
		};
		for(const auto& [tool, arguments] : calls) {
			const reply run = tools.call(tool, arguments.fields());
			test.check(tool + " takes a name with a blank for one path, and says how to give two", run.isError
				&& run.says("\"build log\" was read as one path: send several as a list, [\"build\",\"log\"]"), run.text);
			test.check(tool + " changed nothing", test.read("build") == content && test.read("log") == content
				&& files::matching(test.pathOf("into/*")).empty(), run.text);
		}
		reply run = tools.call("ft_rm", {{"files", "build, log"}});
		test.check("a comma parts no paths to delete either", run.isError && files::exists("build") && files::exists("log")
			&& run.says("send several as a list, [\"build\",\"log\"]"), run.text);
		run = tools.call("ft_link", {{"paths", both}});
		test.check("ft_link looks at the one path given", run.says("build log"), run.text);
		run = tools.call("ft_mkdir", {{"paths", Json::list({"build log"})}});
		test.check("ft_mkdir makes the folder named, whatever its words name", !run.isError && files::isFolder("build log"),
			run.text);
		test.write("notes", content);
		run = tools.call("ft_ls", {{"paths", Json::list({"log notes"})}});
		test.check("a tool that reads still takes the words for paths", !run.isError && text::startsWith(run.text, "2 files"),
			run.text);
	}

	// The server's own folder holds the same names as the base.
	void numbersForPaths(testCase& test) {
		const std::string served = test.newFolder();
		for(const std::string name : {"2024", "2025"}) {
			test.write(served + "/" + name, "old\n");
			test.write(name, "old\n");
		}
		const auto call = [&](const std::string& tool, const Json& arguments) {
			return mcpSuite::callTool(tool, Json::object({{"base", test.folder()}}).with(arguments), served);
		};
		reply run = call("ft_rm", Json::object({{"files", Json::list({2024})}}));
		test.check("a number in a list of paths is a name in the base", !run.isError && !files::exists("2024")
			&& files::exists(served + "/2024"), run.text);
		run = call("ft_replace", Json::object({{"search", "old"}, {"replacement", 7}, {"files", Json::list({2025})}}));
		test.check("also beside a number that is a text", !run.isError && test.read("2025") == "7\n"
			&& test.read(served + "/2025") == "old\n", run.text);
		run = call("ft_rm", Json::object({{"file", 2025}}));
		test.check("and so is one given alone", !run.isError && !files::exists("2025") && files::exists(served + "/2025"),
			run.text);
		run = call("ft_mv", Json::object({{"moves", Json::list({2025, 2026})}}));
		test.check("but two numbers are no pair of a move", run.isError
			&& run.text == "moves[0] must be an object {from, to}" && files::exists(served + "/2025")
			&& !files::exists(served + "/2026"), run.text);
	}

	void optionsOfARegex(testCase& test) {
		test.write("a.txt", "Old old\n");
		const basedTools tools(test);
		const Json::Object plain = {{"search", "old"}, {"replacement", "new"}, {"files", Json::list({"a.txt"})}};
		const std::vector<std::pair<std::string, Json>> options = {{"ignore_case", true}, {"multiline", true},
			{"dotall", true}, {"window", 3}};
		for(const auto& [name, value] : options) {
			Json::Object arguments = plain;
			arguments[name] = value;
			const reply run = tools.call("ft_replace", arguments);
			test.check(name + " without regex is refused", run.isError
				&& run.text == name + " works only with regex=true, so nothing ran" && test.read("a.txt") == "Old old\n", run.text);
		}
		Json::Object arguments = plain;
		arguments["ignore_case"] = false;
		reply run = tools.call("ft_replace", arguments);
		test.check("one that is off is no matter", !run.isError && test.read("a.txt") == "Old new\n", run.text);
		arguments["ignore_case"] = true;
		arguments["regex"] = true;
		run = tools.call("ft_replace", arguments);
		test.check("and with regex it counts", !run.isError && test.read("a.txt") == "new new\n", run.text);
	}

	void sourcesWithoutAPlace(testCase& test) {
		for(const std::string name : {"a", "b", "c"}) test.write(name, name);
		const basedTools tools(test);
		const Json two = Json::list({"a", "b"});
		const Json moves = Json::list({Json::object({{"from", "c"}, {"to", "d"}})});
		const std::vector<Json> calls = {Json::object({{"from", two}}), Json::object({{"from", two}, {"to", false}}),
			Json::object({{"from", two}, {"moves", moves}})};
		for(const std::string tool : {"ft_cp", "ft_mv"}) {
			for(Json arguments : calls) {
				arguments["force"] = true;
				const reply run = tools.call(tool, arguments.fields());
				test.check(tool + " " + arguments.plain() + " does not take the last source for the place", run.isError
					&& text::startsWith(run.text, "to is required with from"), run.text);
				test.check("and leaves the files as they were", test.read("a") == "a" && test.read("b") == "b"
					&& test.read("c") == "c" && !files::exists("d"), run.text);
			}
		}
		reply run = tools.call("ft_cp", {{"from", false}, {"moves", moves}});
		test.check("moves alone need no to", !run.isError && test.read("d") == "c", run.text);
		run = tools.call("ft_mv", {{"from", "a"}, {"to", "e"}});
		test.check("and one with its place moves", !run.isError && test.read("e") == "a" && !files::exists("a"), run.text);
	}

	void namesInBrackets(testCase& test) {
		test.write("ax.c", "");
		test.write("by.h", "");
		test.write("cz.c", "");
		const basedTools tools(test);
		reply run = tools.call("ft_ls", {{"paths", Json::list({"[ab]*.[ch]"})}});
		test.check("a glob that starts and ends with a set is a glob", !run.isError && run.says("ax.c") && run.says("by.h")
			&& !run.says("cz.c"), run.text);
		run = tools.call("ft_write", {{"file", "[id]"}, {"content", "page\n"}});
		test.check("a name in brackets is a name", !run.isError && test.read("[id]") == "page\n", run.text);
		run = tools.call("ft_write", {{"file", "[\"one.txt\"]"}, {"content", "x\n"}});
		test.check("a JSON list of one is still refused", run.isError && run.says("pass \"one.txt\""), run.text);
		run = tools.call("ft_write", {{"file", "[\"one.txt\", \"two.txt\"]"}, {"content", "x\n"}});
		test.check("and so is one of two", run.isError && run.says("is a JSON list in one string"), run.text);
		test.check("and neither is written", files::matching(test.pathOf("*.txt*")).empty(), run.text);
	}

	void patternsOfTwoLines(testCase& test) {
		test.write("a.txt", "one\ntwo\nthree\n");
		const basedTools tools(test);
		const Json files = Json::list({"a.txt"});
		const std::string refusal = " holds a line break, which parts two patterns; write it as an escape, or give the text "
			"alone as pattern";
		reply run = tools.call("ft_grep", {{"matches", Json::list({"one\ntwo"})}, {"files", files}, {"multiline", true}});
		test.check("a pattern over two lines is not cut into two", run.isError && run.text == "matches[0]" + refusal, run.text);
		run = tools.call("ft_grep", {{"matches", Json::list({"three"})}, {"pattern", "one\ntwo"}, {"files", files},
			{"multiline", true}});
		test.check("nor is the one beside matches", run.isError && run.text == "pattern" + refusal, run.text);
		run = tools.call("ft_grep", {{"matches", Json::list({"one\\ntwo"})}, {"files", files}, {"multiline", true}});
		test.check("the escape is the way to give it", !run.isError && run.says("one"), run.text);
		run = tools.call("ft_grep", {{"pattern", "one\ntwo"}, {"files", files}, {"multiline", true}});
		test.check("and so is pattern alone", !run.isError && run.says("one"), run.text);
		run = tools.call("ft_grep", {{"matches", Json::list({"one\nthree"})}, {"files", files}});
		test.check("line by line the two are two patterns", !run.isError && run.says("1:one") && run.says("3:three"), run.text);
	}

	const testGroup GROUP("mcp", {{"false for a text", falseForAText}, {"names with blanks", namesWithBlanks},
		{"numbers for paths", numbersForPaths}, {"options of a regex without one", optionsOfARegex},
		{"sources without a place", sourcesWithoutAPlace}, {"names in brackets", namesInBrackets},
		{"patterns of two lines", patternsOfTwoLines}});
}
