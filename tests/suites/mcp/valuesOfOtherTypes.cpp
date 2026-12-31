// Values in another JSON type than the parameter's: a number with many digits or a boolean for a text, an empty text for
// a list, and null for a parameter that is not given.
#include "files.h"
#include "mcpCalls.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::step;
	using reply = mcpClient::reply;

	const std::string PRINT_ARGUMENTS = "import sys; print(sys.argv[1:])";
	const std::string PRINT_INPUT = "import sys; print(repr(sys.stdin.read()))";

	Json python(const std::string& code, const Json::Object& others = {}) {
		return Json::object({{"command", "python3"}, {"args", Json::list({"-c", code})}}).with(others);
	}

	void digitsOfANumber(testCase& test) {
		const basedTools tools(test);
		reply run = tools.call("ft_exec", {{"command", "python3"},
			{"args", Json::list({"-c", PRINT_ARGUMENTS, 1735689600.123456, 0.1, 2.0, 7})}});
		test.check("a program gets every digit of a number among its arguments",
			!run.isError && run.says("['1735689600.123456', '0.1', '2', '7']"), run.text);
		run = tools.call("ft_exec", python(PRINT_INPUT, {{"stdin", 1735689600.123456}}).fields());
		test.check("and of one that is its stdin", !run.isError && run.says("'1735689600.123456'"), run.text);
		run = tools.call("ft_write", {{"file", "number.txt"}, {"content", 1735689600.123456}});
		test.check("so does a file", !run.isError && text::startsWith(test.read("number.txt"), "1735689600.123456"),
			run.text + "\n" + test.read("number.txt"));
		run = tools.call("ft_stats", {{"numbers", Json::list({1735689600.123456, 1735689600.123456})}, {"stats", "max"}});
		const reply written = tools.call("ft_stats",
			{{"numbers", Json::list({"1735689600.123456", "1735689600.123456"})}, {"stats", "max"}});
		test.check("ft_stats reads a number as it does the same one written as text",
			!run.isError && run.text == written.text, run.text + "\n" + written.text);
	}

	void booleansForAText(testCase& test) {
		test.write("logs/a1.log", "one\n");
		test.write("logs/b.log", "two\n");
		const basedTools tools(test);
		reply run = tools.call("ft_rm", {{"files", Json::list({"logs"})}, {"regex", true}});
		test.check("ft_rm regex=true deletes nothing", run.isError && files::isFile("logs/a1.log")
			&& files::isFile("logs/b.log"), run.text);
		test.check("and says why", run.text == "ft_rm: regex must be text, not true, so nothing ran", run.text);
		run = tools.call("ft_write", {{"file", "flag.txt"}, {"content", true}});
		test.check("true is no content", run.isError && !files::exists("flag.txt")
			&& run.text == "ft_write: content must be text, not true, so nothing ran", run.text);
		run = tools.call("ft_write", {{"file", "flag.txt"}, {"content", false}});
		test.check("nor is false", run.isError && !files::exists("flag.txt")
			&& run.says("content must be text, not false"), run.text);
		run = tools.call("ft_exec", {{"command", "python3"}, {"args", Json::list({"-c", PRINT_ARGUMENTS, true})}});
		test.check("true is no argument of a program", run.isError && run.says("args[2] must be text, not true"), run.text);
		run = tools.call("ft_exec", {{"command", "python3"}, {"args", Json::list({"-c", PRINT_ARGUMENTS, false})}});
		test.check("nor is false one", run.isError && run.says("args[2] must be text, not false"), run.text);
		run = tools.call("ft_grep", {{"matches", Json::list({"one", true})}, {"files", Json::list({"logs"})}});
		test.check("nor is true a pattern", run.isError && run.says("matches[1] must be text, not true"), run.text);
		run = tools.pipe({step("exec", {{"command", "python3"}, {"args", true}})});
		test.check("a single value is refused by its parameter's name alone",
			run.isError && run.says("args must be text, not true"), run.text);
	}

	void booleansForStdin(testCase& test) {
		const basedTools tools(test);
		for(const bool given : {true, false}) {
			const std::string words = "stdin must be text, not " + Json(given).plain();
			reply run = tools.call("ft_exec", python(PRINT_INPUT, {{"stdin", given}}).fields());
			test.check(words + ", for a call", run.isError && run.says(words), run.text);
			run = tools.call("ft_each", {{"items", Json::list({"a"})},
				{"step", python(PRINT_INPUT, {{"tool", "exec"}, {"stdin", given}})}});
			test.check(words + ", for the step of ft_each", run.isError && run.says(words), run.text);
			run = tools.pipe({step("exec", python(PRINT_INPUT, {{"stdin", given}}).fields())});
			test.check(words + ", for a step of ft_pipe", run.isError && run.says(words), run.text);
		}
	}

	void booleansThatStay(testCase& test) {
		test.write("logs/a.log", "b\na\nb\n");
		test.makeLink("missing.txt", "logs/dangling");
		const basedTools tools(test);
		const Json logs = Json::list({"logs/a.log"});
		reply run = tools.call("ft_tally", {{"files", logs}});
		const std::string byCount = run.text;
		for(const Json& given : {Json(true), Json("true"), Json(false)}) {
			run = tools.call("ft_tally", {{"files", logs}, {"sort", given}});
			test.check("ft_tally sort=" + given.plain() + " is the order by count",
				!run.isError && run.text == byCount, run.text);
		}
		run = tools.call("ft_find", {{"paths", Json::list({"logs"})}, {"name", false}, {"regex", false}});
		test.check("false for an optional text is one not given", !run.isError && run.says("a.log"), run.text);
		run = tools.call("ft_link", {{"broken", true}, {"paths", Json::list({"logs"})}});
		test.check("ft_link broken=true is its mode", !run.isError && run.says("logs/dangling -> missing.txt"), run.text);
		run = tools.pipe({step("link", {{"broken", true}, {"paths", Json::list({"logs"})}})});
		test.check("in a step too", !run.isError && run.says("logs/dangling -> missing.txt"), run.text);
		run = tools.call("ft_wait", {{"file", "logs/none"}, {"gone", true}, {"timeout", 1}});
		test.check("ft_wait gone=true speaks of file", !run.isError && run.says("read file with gone=true as gone="), run.text);
	}

	void emptyTextForAList(testCase& test) {
		test.write("a.txt", "one\n");
		const basedTools tools(test);
		reply run = tools.call("ft_each", {{"items", ""}, {"files", Json::list({"a.txt"})},
			{"step", step("show", {{"file", "{item}"}})}});
		test.check("ft_each with items=\"\" beside files runs over the files",
			!run.isError && text::startsWith(run.text, "1 item: 1 ok"), run.text);
		run = tools.call("ft_exec", {{"command", "python3 -V"}, {"args", ""}});
		test.check("args=\"\" is no argument", !run.isError && run.says("Python 3"), run.text);
		run = tools.call("ft_ps", {{"holding", ""}, {"limit", 1}});
		test.check("ft_ps holding=\"\" lists processes", !run.says("holding"), run.text);
		run = tools.call("ft_grep", {{"pattern", "one"}, {"files", ""}});
		test.check("a list that is required is still missed", run.isError && run.says("files is required"), run.text);
	}

	void nullForNotGiven(testCase& test) {
		test.write("src/a.txt", "one\n");
		const basedTools tools(test);
		reply run = tools.call("ft_find", {{"paths", nullptr}, {"path", "src"}});
		test.check("paths=null leaves room for path", !run.isError && run.says("src/a.txt")
			&& run.says("note: read path as paths"), run.text);
		run = tools.pipe({step("find", {{"paths", nullptr}, {"path", "src"}})});
		test.check("in a step too", !run.isError && run.says("src/a.txt"), run.text);
		run = tools.call("ft_link", {{"broken", nullptr}, {"target", "a.txt"}, {"link", "src/b.txt"}});
		test.check("a null beside other parameters changes nothing", !run.isError && files::isLink("src/b.txt"), run.text);
		run = tools.call("ft_find", {{"paths", Json::list({"src"})}, {"nonsense", nullptr}});
		test.check("a name the tool does not take is refused with null as well",
			run.isError && run.says("ft_find takes no nonsense"), run.text);
		run = tools.call("ft_batch", {{"src/a.txt", Json::list({Json::object({{"op", "replace"}, {"anchor", "one"},
			{"with", "two"}})})}, {"dry", nullptr}});
		test.check("ft_batch, which takes any name, edits as before",
			!run.isError && test.read("src/a.txt") == "two\n", run.text);
	}

	const testGroup GROUP("mcp", {{"every digit of a number for a text", digitsOfANumber},
		{"booleans for a text", booleansForAText}, {"booleans for stdin", booleansForStdin},
		{"booleans that mean something", booleansThatStay}, {"an empty text for a list", emptyTextForAList},
		{"null for a parameter not given", nullForNotGiven}});
}
