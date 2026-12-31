// What ft_each hands to its step for an item, and what it says of the items that failed.
#include "mcpCalls.h"
#include "process.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::step;
	using reply = mcpClient::reply;

	Json python(const std::string& code, const std::string& argument = "{item}") {
		return step("exec", {{"command", Json::list({"python3", "-c", code, argument})}});
	}

	void emptyInput(testCase& test) {
		test.write("empty.txt", "");
		const basedTools tools(test);
		const Json show = step("show", {{"file", "{item}"}});
		reply run = tools.pipe({step("exec", {{"command", Json::list({"sort", "empty.txt"})}}),
			step("each", {{"pipe", "text"}, {"step", show}})});
		test.check("ft_each fed an empty output has no items, which is no error",
			!run.isError && run.says("0 items: stdin named nothing"), run.text);
		run = tools.call("ft_each", {{"step", show}});
		test.check("but a call that gives no source is refused", run.isError && run.says("give one of items"), run.text);
	}

	void namesInACommandLine(testCase& test) {
		test.write("my file.txt", "with a blank\n");
		test.write("it's.txt", "with a quote\n");
		test.write("other.md", "1\n2\n");
		const basedTools tools(test);
		const Json sorting = step("exec", {{"command", "sort {item}"}});
		reply run = tools.call("ft_each", {{"files", Json::list({"*.txt"})}, {"step", sorting}});
		test.check("a file's name is one word of a command given as one text, whatever is in it",
			run.says("2 items: 2 ok") && run.says("with a blank") && run.says("with a quote"), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"my file.txt"})}, {"step", sorting}});
		test.check("and so is an item that names a file", run.says("1 item: 1 ok") && run.says("with a blank"), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"-r other.md"})}, {"step", sorting}});
		test.check("any other item is as many words as it holds",
			run.says("1 item: 1 ok") && run.says("-r other.md  ok  2"), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"sort other.md"})},
			{"step", step("exec", {{"command", "{item}"}})}});
		test.check("and an item may be the whole command", run.says("1 item: 1 ok"), run.text);
		run = tools.call("ft_each", {{"files", Json::list({"other.md"})},
			{"step", step("exec", {{"command", "sort {item} | uniq"}})}});
		test.check("a command with shell syntax is still refused", run.says("1 failed") && run.says("shell syntax (|)"),
			run.text);
	}

	void failuresThatDiffer(testCase& test) {
		const basedTools tools(test);
		const Json items = Json::list({"7", "8", "9"});
		reply run = tools.call("ft_each", {{"items", items},
			{"step", python("import sys; print('failed'); sys.exit(int(sys.argv[1]))")}});
		test.check("failures with other exit codes are not one failure", !run.says("same for all")
			&& run.says("exit 7") && run.says("exit 8") && run.says("exit 9"), run.text);
		run = tools.call("ft_each", {{"items", items},
			{"step", python("import sys; print('failed\\n' + 'disk net auth'.split()[int(sys.argv[1]) - 7]); exit(1)")}});
		test.check("nor are those that differ after their first line", !run.says("same for all")
			&& run.says("\ndisk") && run.says("\nnet") && run.says("\nauth"), run.text);
		run = tools.call("ft_each", {{"items", items},
			{"step", python("import sys; print('failed\\nno', sys.argv[1]); sys.exit(1)")}});
		test.check("those that differ in the item alone are", run.says("same for all 3 items: failed"), run.text);
		run = tools.call("ft_each", {{"items", items}, {"step", python("print('failed\\nin line 7'); exit(1)")}});
		test.check("and so are those with one output, though it holds the text of an item",
			run.says("same for all 3 items: failed"), run.text);
	}

	void foldersNotDoubled(testCase& test) {
		for(const std::string stem : {"a", "b"}) test.write("d/" + stem + ".json", "{}");
		const basedTools tools(test);
		const Json files = Json::list({"d/*.json"});
		const std::string cause = "which does not exist, while {item} itself";
		reply run = tools.call("ft_each", {{"files", files}, {"step", step("exec", {{"command", "sort d/{item}"}})}});
		test.check("a command line is not taken for a path with a doubled folder",
			run.says("same for all 2 items") && !run.says(cause), run.text);
		run = tools.call("ft_each", {{"files", files},
			{"step", step("exec", {{"command", "sort"}, {"args", Json::list({"--files0-from=d/{item}"})}})}});
		test.check("nor is an option", run.says("same for all 2 items") && !run.says(cause), run.text);
		run = tools.call("ft_each", {{"files", files}, {"step", step("show", {{"file", "d/{item}.bak"}})}});
		test.check("nor a path that goes on after the item", run.says("same for all 2 items") && !run.says(cause), run.text);
		run = tools.call("ft_each", {{"files", files},
			{"step", step("exec", {{"command", Json::list({"sort", "d/{item}"})}})}});
		test.check("one argument that is such a path is", run.says("d/{item} names d/d/a.json, " + cause), run.text);
	}

	void longErrors(testCase& test) {
		const basedTools tools(test);
		const Json failing = python("print('x' * 200 + 'END'); exit(1)");
		reply run = tools.call("ft_each", {{"items", Json::list({"a"})}, {"step", failing}});
		test.check("an error of one line that its row cuts is shown whole below", run.says("---- a: exit 1")
			&& run.says("xEND"), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"a", "b"})}, {"step", failing}});
		test.check("and so is one that all items share", run.says("same for all 2 items") && run.says("xEND"), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"a"})}, {"step", python("print('short'); exit(1)")}});
		test.check("one that fits its row is not said twice", text::countOf(run.text, "short") == 1, run.text);
	}

	void linesOfLongOutputs(testCase& test) {
		const basedTools tools(test);
		reply run = tools.call("ft_each", {{"items", Json::list({"a"})},
			{"step", python("print('\\n'.join('line %d' % n for n in range(1, 20001))); exit(1)")}});
		test.check("the lines not shown of a failure count all it wrote",
			run.says("\nline 30\n… 19970 more lines"), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"a"})}, {"step", python("print('x' * 300000); exit(1)")}});
		test.check("one endless line is cut, and says by how much",
			run.text.size() < 25000 && run.says("\n… 280000 more bytes"), std::to_string(run.text.size()) + " bytes");
	}

	void stepsWithABase(testCase& test) {
		test.write("src/a.txt", "the item\n");
		test.write("other/copies/src/a.txt", "the copy\n");
		const basedTools tools(test);
		const Json files = Json::list({"src/*.txt"});
		reply run = tools.call("ft_each", {{"files", files},
			{"step", step("exec", {{"base", "other"}, {"command", Json::list({"sort", "{item}"})}})}});
		test.check("a file goes whole into a step with a base of its own, and its row names it short",
			run.says("\nsrc/a.txt  ok  the item"), run.text);
		run = tools.call("ft_each", {{"files", files},
			{"step", step("exec", {{"base", "other"}, {"command", "sort"}})}});
		test.check("and so it does as the last argument", run.says("\nsrc/a.txt  ok  the item"), run.text);
		run = tools.call("ft_each", {{"files", files},
			{"step", step("exec", {{"base", "other"}, {"command", "sort copies/{item}"}})}});
		test.check("below a folder it stays relative", run.says("\nsrc/a.txt  ok  the copy"), run.text);
		run = tools.call("ft_each", {{"files", files},
			{"step", step("exec", {{"base", "{dir}"}, {"command", "sort {basename}"}})}});
		test.check("and a base may be the folder of the item", run.says("\nsrc/a.txt  ok  the item"), run.text);
	}

	void filesOfPrograms(testCase& test) {
		test.write("src/a.txt", "needle a\n");
		test.write("src/b.txt", "needle b\n");
		const basedTools tools(test);
		const reply run = tools.pipe({step("each", {{"items", Json::list({"a", "b"})},
			{"step", python("import sys; print('src/' + sys.argv[1] + '.txt')")}}),
			step("grep", {{"pipe", "files"}, {"pattern", "needle"}})});
		test.check("the files that programs name are read out of what they print",
			run.says("needle a") && run.says("needle b"), run.text);
	}

	void bracesOfCode(testCase& test) {
		const basedTools tools(test);
		const Json items = Json::list({"a"});
		const std::string code = "import sys; d = {}; print(type(d).__name__, sys.argv[1:])";
		reply run = tools.call("ft_each", {{"items", items}, {"step", python(code, "{}")}});
		test.check("{} within code is code, and as a word of its own the item", run.says("dict ['a']"), run.text);
		run = tools.call("ft_each", {{"items", items},
			{"step", step("exec", {{"command", "python3 -c '" + code + "' {}"}})}});
		test.check("in a command given as one text too", run.says("dict ['a']"), run.text);
		run = tools.call("ft_each", {{"items", items},
			{"step", step("exec", {{"command", "python3"}, {"args", Json::list({"-c", code, "--name={}"})}})}});
		test.check("and in args, where it may be a part of a word", run.says("dict ['--name=a']"), run.text);
	}

	void messagesAreNoData(testCase& test) {
		test.write("a.txt", "needle\n");
		const basedTools tools(test);
		const Json items = Json::list({"a.txt", "none.txt"});
		const Json show = step("show", {{"file", "{item}"}});
		reply run = tools.pipe({step("each", {{"items", items}, {"step", show}}),
			step("exec", {{"pipe", "text"}, {"command", "sort"}})});
		test.check("the message of a failed call is not handed to the next step", run.says("1 ok, 1 failed")
			&& run.says("needle") && !run.says("no such file"), run.text);
		run = tools.call("ft_each", {{"items", items}, {"step", show}});
		test.check("but its row has it", run.says("no such file"), run.text);
	}

	void filtersThatDoNotCompile(testCase& test) {
		test.write("a.txt", "needle\n");
		const reply run = basedTools(test).call("ft_each", {{"items", Json::list({"needle", "a(b"})},
			{"step", step("show", {{"file", "a.txt"}, {"filter", "{item}"}})}});
		test.check("an item that makes no regex of the filter fails alone", !run.isError
			&& run.says("2 items: 1 ok, 1 failed") && run.says("filter is not a PCRE that compiles"), run.text);
	}

	const testGroup GROUP("mcp", {{"ft_each fed nothing", emptyInput},
		{"names of items in a command line", namesInACommandLine}, {"failures of items that differ", failuresThatDiffer},
		{"folders that are not doubled", foldersNotDoubled}, {"long errors of items", longErrors},
		{"lines of a failed item's long output", linesOfLongOutputs}, {"items of a step with a base", stepsWithABase},
		{"files that an item's program names", filesOfPrograms}, {"braces in the code of a step", bracesOfCode},
		{"messages of failed items in a pipe", messagesAreNoData},
		{"items that make a filter no regex", filtersThatDoNotCompile}});
}
