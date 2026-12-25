// ft_each: one step for each item, alone and in a pipe.
#include "files.h"
#include "mcpCalls.h"
#include "regex.h"

#include <algorithm>

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::step;

	// Exits with 4 for the argument bad.
	void writeCheck(testCase& test) {
		test.write("check.php", "<?php\nif($argv[1] === 'bad') { echo \"bad input: $argv[1]\\nsecond line\\n\"; exit(4); }\n"
			"echo \"checked $argv[1]\\n\";\n");
	}

	void writeTexts(testCase& test) {
		test.write("src/a.txt", "needle here\n");
		test.write("src/b.txt", "nothing\n");
	}

	Json checkOf(const std::string& argument) {
		return step("run", {{"file", "check.php"}, {"args", Json::list({argument})}});
	}

	const Json THREE_ITEMS = Json::list({"one", "bad", "three"});
	const Json SHOW_ITEM = step("show", {{"file", "{item}"}});

	void resultsOfItems(testCase& test) {
		if(process::find("php").empty()) return;
		writeCheck(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_each", {{"items", THREE_ITEMS}, {"step", checkOf("{item}")}});
		test.check("ft_each says the counts first",
			!run.isError && text::startsWith(run.text, "3 items: 2 ok, 1 failed, 0 found nothing"), run.text);
		test.check("ft_each gives one row per item with its first output line",
			regex::matches("~^one\\s+ok\\s+checked one$~m", run.text)
			&& regex::matches("~^bad\\s+exit 4\\s+bad input: bad$~m", run.text), run.text);
		test.check("ft_each shows the whole output of a failed item",
			run.says("---- bad: exit 4\nbad input: bad\nsecond line"), run.text);
		test.check("ft_each does not repeat the output of a success", text::countOf(run.text, "checked one") == 1, run.text);
		run = tools.call("ft_each", {{"items", THREE_ITEMS}, {"stop_on_failure", true}, {"step", checkOf("{item}")}});
		test.check("ft_each stop_on_failure stops at the first failure and says what did not run", !run.says("checked three")
			&& run.says("stopped at the first failure; 1 item not run"), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"a", "b", "c"})}, {"max_items", 2}, {"step", checkOf("{item}")}});
		test.check("ft_each max_items runs the first items and names the rest",
			text::startsWith(run.text, "2 items: 2 ok") && run.says("max_items 2: 1 more item not run"), run.text);
	}

	void itemsFromFiles(testCase& test) {
		writeTexts(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_each", {{"files", Json::list({"src/*.txt"})},
			{"step", step("grep", {{"pattern", "needle"}, {"files", Json::list({"{item}"})}})}});
		test.check("ft_each from_files runs an ft tool per file and counts found nothing",
			text::startsWith(run.text, "2 items: 1 ok, 0 failed, 1 found nothing")
			&& regex::matches("~^src/b\\.txt\\s+nothing\\s+no match for needle in src/b\\.txt$~m", run.text), run.text);
		run = tools.call("ft_each", {{"files", Json::list({"src/*.none"})}, {"step", SHOW_ITEM}});
		test.check("ft_each with no items answers without an error",
			!run.isError && text::startsWith(run.text, "0 items") && run.says("src/*.none"), run.text);
		run = tools.call("ft_each", {{"files", Json::list({"src/none.txt"})}, {"step", step("exec", {{"command", "sort"}})}});
		test.check("a path given in files goes in though no file has it, so its row says so",
			text::startsWith(run.text, "1 item: 0 ok, 1 failed") && run.says("src/none.txt"), run.text);
	}

	void eachInPipe(testCase& test) {
		if(process::find("php").empty()) return;
		writeCheck(test);
		writeTexts(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({
			step("grep", {{"pattern", "needle|nothing"}, {"files", Json::list({"src/*.txt"})}, {"files_only", true}}),
			step("each", {{"pipe", "files"}, {"step", checkOf("{basename}")}})});
		test.check("ft_each in ft_pipe takes the files the previous step names",
			run.says("2 items: 2 ok") && run.says("checked b.txt"), run.text);
		run = tools.pipe({step("each", {{"items", THREE_ITEMS}, {"step", checkOf("{item}")}}),
			step("grep", {{"pipe", "text"}, {"pattern", "^checked"}})});
		test.check("ft_each in ft_pipe hands on every call's output, not its rows",
			run.says("checked three") && !run.says(" ok ") && run.says("3 items: 2 ok, 1 failed"), run.text);
		run = tools.pipe({
			step("grep", {{"pattern", "needle"}, {"files", Json::list({"src/a.txt"})}, {"only_matching", true}}),
			step("each", {{"pipe", "text"}, {"step", checkOf("{item}")}})});
		test.check("ft_each in ft_pipe takes piped text one item per line", run.says("checked needle"), run.text);
	}

	void passedOverByCase(testCase& test) {
		for(const std::string name : {"a.cr2", "B.CR2", "c.Cr2"}) test.write("photos/" + name, "raw\n");
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_each", {{"files", Json::list({"photos/*.cr2"})}, {"step", SHOW_ITEM}});
		test.check("ft_each notes the files its glob passed over by case, in the wording every tool uses", !run.isError
			&& text::startsWith(run.text, "1 item: 1 ok")
			&& run.says("note: 2 more files match photos/*.cr2 if case is ignored: photos/B.CR2, photos/c.Cr2; "
				"files=[\"photos/*.[cC][rR]2\"] selects them"), run.text);
		run = tools.call("ft_find", {{"paths", Json::list({"photos"})}, {"name", "*.cr2"}, {"type", "f"}});
		test.check("ft_find notes the files its name passed over by case, with the iname that selects them", !run.isError
			&& run.says("note: 2 more files match *.cr2 if case is ignored: photos/B.CR2, photos/c.Cr2; "
				"iname=\"*.cr2\" selects them"), run.text);
		run = tools.call("ft_find", {{"paths", Json::list({"photos"})}, {"iname", "*.cr2"}, {"type", "f"}});
		test.check("ft_find with iname has no case note", !run.isError && !run.says("if case is ignored"), run.text);
	}

	const std::string FILE_AS_ARGUMENT = "note: the step names no {item}, so each file went in as its last argument";

	void stepsWithoutItem(testCase& test) {
		if(process::find("php").empty()) return;
		writeCheck(test);
		writeTexts(test);
		test.write("count.php", "<?php\nfile_put_contents('count.txt', 'x', FILE_APPEND);\n"
			"echo count($argv) - 1, ' of ', filesize('count.txt'), \"\\n\";\n");
		const Json count = step("run", {{"file", "count.php"}});
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_each", {{"items", Json::list({"1", "2", "3"})}, {"step", count}});
		test.check("ft_each repeats a step that names no {item}, once for each, saying so",
			text::startsWith(run.text, "3 items: 3 ok") && files::size("count.txt") == 3 && run.says("0 of 3")
			&& run.says("note: the step names no {item}, so it ran the same for each item"), run.text);
		run = tools.call("ft_each", {{"files", Json::list({"src/*.txt"})}, {"step", step("run", {{"file", "check.php"}})}});
		test.check("but a program takes each file as its last argument", text::startsWith(run.text, "2 items: 2 ok")
			&& run.says("checked src/a.txt") && run.says(FILE_AS_ARGUMENT), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"src/a.txt", "src/none.txt"})}, {"step", count}});
		test.check("where only some items are files nothing runs", run.isError
			&& run.says("only some items are files: put {item}") && files::size("count.txt") == 3, run.text);
	}

	void namesInStep(testCase& test) {
		if(process::find("php").empty()) return;
		writeCheck(test);
		writeTexts(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_each",
			{{"files", Json::list({"src/*.txt"})}, {"step", checkOf("{stem}.{ext} in {dir}")}});
		test.check("ft_each fills basename parts of a path item", run.says("checked a.txt in src"), run.text);
		run = tools.call("ft_each",
			{{"items", Json::list({"a"})}, {"step", step("run", {{"code", "function f() {} f();"}})}});
		test.check("but not the braces of code",
			text::startsWith(run.text, "1 item: 1 ok") && run.says("names no {item}"), run.text);
	}

	void otherWaysToName(testCase& test) {
		writeTexts(test);
		test.write("abc.txt", "abc");
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_each", {{"items", Json::list({"src/a.txt src/b.txt"})},
			{"step", step("exec", {{"command", "cmp"}})}});
		test.check("and each of an item's words that are files",
			run.says("src/a.txt src/b.txt differ") && run.says(FILE_AS_ARGUMENT), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"src/a.txt"})}, {"step", Json::list({"sort", "{}"})}});
		test.check("a step given as a plain list of words is an exec step",
			text::startsWith(run.text, "1 item: 1 ok") && run.says("needle here"), run.text);
		const Json abc = Json::list({"abc.txt"});
		run = tools.call("ft_each", {{"items", abc}, {"step", step("stat", {{"paths", Json::list({"{}"})}})}});
		test.check("ft_each reads {} as {item}", text::startsWith(run.text, "1 item: 1 ok"), run.text);
		run = tools.call("ft_each", {{"items", abc}, {"step", step("stat", {{"paths", Json::list({"{file}"})}})}});
		test.check("and {file} too", text::startsWith(run.text, "1 item: 1 ok"), run.text);
	}

	void refusals(testCase& test) {
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_each",
			{{"items", Json::list({"a"})}, {"step", step("batch", {{"x", "{item}"}})}});
		test.check("ft_each refuses an editor as its step", run.isError && run.says("batch"), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"a"})},
			{"step", step("git", {{"dir", test.folder()}, {"args", Json::list({"commit", "-m", "{item}"})}})}});
		test.check("ft_each refuses a git commit", run.isError && run.says("ft_git"), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"a"})}, {"files", Json::list({"x"})}, {"step", SHOW_ITEM}});
		test.check("ft_each wants one item source", run.isError && run.says("one of"), run.text);
	}

	// The line of an error is cut after 160 bytes. With some of these folders that is within the name of the file.
	void sharedFailureOfLongPaths(testCase& test) {
		const basedTools tools(test);
		const long long shortest = std::max(1LL, 125 - static_cast<long long>(test.folder().size()));
		for(long long length = shortest; length < shortest + 20; length++) {
			const std::string folder = text::repeat("d", length);
			for(const std::string stem : {"a", "b", "c"}) test.write(folder + "/" + stem + ".json", "{}");
			const mcpClient::reply run = tools.call("ft_each",
				{{"files", Json::list({folder + "/*.json"})}, {"step", step("show", {{"file", "d/{item}"}})}});
			test.check("a failure that every item shares is one row, however long their paths are",
				run.says("same for all 3 items") && run.says("d/{item} names d/" + folder + "/a.json"), run.text);
		}
	}

	void sharedFailure(testCase& test) {
		for(const std::string stem : {"a", "b", "c"}) test.write("d/" + stem + ".json", "{}");
		const mcpClient::reply run = basedTools(test).call("ft_each",
			{{"files", Json::list({"d/*.json"})}, {"step", step("show", {{"file", "d/{item}"}})}});
		test.check("ft_each with a doubled folder gives one row naming the cause and {item}/{basename}",
			text::countOf(run.text, "\n") < 8 && run.says("same for all 3 items")
			&& run.says("d/{item} names d/d/a.json, which does not exist") && run.says("d/{basename}"), run.text);
	}

	const testGroup GROUP("mcp", {{"ft_each of items", resultsOfItems}, {"ft_each of files", itemsFromFiles},
		{"ft_each in a pipe", eachInPipe}, {"files passed over by case", passedOverByCase},
		{"ft_each steps without {item}", stepsWithoutItem}, {"parts of an item in a step", namesInStep},
		{"other ways to name an item", otherWaysToName}, {"refusals of ft_each", refusals},
		{"a failure every item shares", sharedFailure},
		{"a failure shared by items with long paths", sharedFailureOfLongPaths}});
}
