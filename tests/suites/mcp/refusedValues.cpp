// Values that no call can mean: a list where one text belongs, a part of a whole number, a word that is no choice.
#include "mcpCalls.h"

namespace {
	using mcpCalls::basedTools;
	using reply = mcpClient::reply;

	void listsForAText(testCase& test) {
		test.write("app.py", "import os\nx = 5\ny = 6\n");
		test.write("access.log", "balance\n");
		const basedTools tools(test);
		reply run = tools.call("ft_grep", {{"pattern", Json::list({"import", "x"})}, {"files", Json::list({"app.py"})}});
		test.check("a list is no pattern, and the refusal names the parameter that takes one", run.isError
			&& run.text == "pattern must be text; matches=[...] takes several", run.text);
		run = tools.call("ft_grep", {{"pattern", Json::list({"import", "access.log"})}, {"files", Json::list({"app.py"})}});
		test.check("also where its second item could be read as a file", run.isError
			&& text::startsWith(run.text, "pattern must be text"), run.text);
		run = tools.call("ft_replace", {{"search", Json::list({"x = 5", "y"})}, {"replacement", "z"},
			{"files", Json::list({"app.py"})}});
		test.check("nor is a list a text to search for", run.isError && run.text == "search must be text"
			&& test.read("app.py") == "import os\nx = 5\ny = 6\n", run.text);
		run = tools.call("ft_def", {{"name", Json::list({"one", "two"})}, {"file", "app.py"}});
		test.check("nor a name", run.isError && run.text == "name must be text", run.text);
		run = tools.call("ft_rm", {{"file", Json::list({"app.py", "access.log"})}});
		test.check("nor one file", run.isError && run.text == "file must be text" && !test.read("app.py").empty(),
			run.text);
		run = tools.call("ft_grep", {{"pattern", Json::list({"import"})}, {"files", Json::list({"app.py"})}});
		test.check("a list of one is read as that one", !run.isError && run.says("import os"), run.text);
	}

	void partsOfANumber(testCase& test) {
		test.write("e.txt", "x\nsecond\nthird\n");
		const basedTools tools(test);
		const auto replaced = [&tools](const Json& expect) {
			return tools.call("ft_replace", {{"files", Json::list({"e.txt"})}, {"search", "x"}, {"replacement", "x"},
				{"expect", expect}});
		};
		for(const Json& part : {Json(1.9), Json("1.9")}) {
			const reply run = replaced(part);
			test.check(part.plain() + " is no whole number", run.isError
				&& run.text == "ft_replace: expect is a whole number, not " + part.plain() + ", so nothing ran", run.text);
		}
		reply run = tools.call("ft_show", {{"reads", Json::list({Json::object({{"file", "e.txt"}, {"start", 2.7}})})}});
		test.check("nor is 2.7 in an entry of reads", run.isError && run.says("start is a whole number, not 2.7"), run.text);
		for(const Json& whole : {Json(1.0), Json("1.0"), Json("1e0"), Json(1)}) {
			run = replaced(whole);
			test.check(whole.plain() + " is one", !run.says("whole number"), run.text);
		}
		run = tools.call("ft_show", {{"file", "e.txt"}, {"start", "2e0"}, {"end", 2.0}});
		test.check("and is read as such", !run.isError && run.says("2:second") && !run.says("3:third"), run.text);
	}

	void wordsThatAreNoChoice(testCase& test) {
		const basedTools tools(test);
		const std::vector<std::pair<std::string, std::string>> choices = {
			{"ft_tmp", "new or list or clean"}, {"ft_snapshot", "save or list or diff or restore or drop"},
			{"ft_archive", "create or list or read or compare or extract"},
			{"ft_job", "start or status or log or stop or clean"}};
		for(const auto& [tool, values] : choices) {
			Json::Object arguments = {{"action", "compress"}};
			if(tool == "ft_archive") arguments["archive"] = "s.tgz";
			const reply run = tools.call(tool, arguments);
			test.check("an action that " + tool + " does not know is refused with those it knows", run.isError
				&& run.text == tool + ": action is " + values + ", not \"compress\", so nothing ran", run.text);
		}
	}

	const testGroup GROUP("mcp", {{"a list for one text", listsForAText}, {"a part of a whole number", partsOfANumber},
		{"a word that is no choice", wordsThatAreNoChoice}});
}
