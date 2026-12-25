// ft_show on several files and ranges in one call, and the notes it gives on what it read.
#include "basedCalls.h"
#include "encoding.h"
#include "regex.h"

namespace {
	using basedCalls::callInBase;
	using basedCalls::parameters;
	using reply = mcpClient::reply;

	const std::string ONE = "$one = 1;";
	const std::string TWO = "$two = 2;";

	reply shown(parameters given) {
		return callInBase("ft_show", given);
	}

	Json file(const std::string& name, parameters others = {}) {
		return Json::object({{"file", name}}).with(Json::object(others));
	}

	// The numbers from 1, a line each.
	std::string numbersTo(int last) {
		std::string lines;
		for(int number = 1; number <= last; number++) lines += std::to_string(number) + "\n";
		return lines;
	}

	void writeFiles(testCase& test) {
		test.write("one.php", "<?php\n$one = 1;\n");
		test.write("two.php", "<?php\n$two = 2;\n");
		test.write("decl.php", "<?php\nfunction alpha() {\n\treturn 1;\n}\n");
		test.write("ten.txt", numbersTo(10));
		test.write("long.txt", numbersTo(40));
	}

	void severalFiles(testCase& test) {
		writeFiles(test);
		reply run = shown({{"files", Json::list({"one.php", "two.php"})}});
		test.check("ft_show files reads several files whole in one call",
			!run.isError && run.says(ONE) && run.says(TWO) && text::countOf(run.text, "(end of file)") == 2, run.text);
		run = shown({{"files", Json::list({"one.php", "two.php"})}, {"map", true}});
		test.check("ft_show files map=true answers with each file map, not its bytes", !run.isError && !run.says(ONE)
			&& run.says("note: map: declarations only") && text::countOf(run.text, "line endings") == 2, run.text);
		run = shown({{"files", Json::list({"decl.php"})}, {"map", true}});
		test.check("ft_show files map lists declarations with line numbers and no body",
			!run.isError && regex::matches("/^\\s+2: function alpha/m", run.text) && !run.says("return 1;"), run.text);
		run = shown({{"files", Json::list({"decl.php", "ten.txt"})}, {"end", 2}});
		test.check("ft_show files with end reads the first lines of each file",
			!run.isError && run.says("2:2") && !run.says("3:3")
			&& text::countOf(run.text, "lines 1-2 of") == 2, run.text);
		run = shown({{"file", "one.php"}, {"files", Json::list({"two.php", "one.php"})}});
		test.check("ft_show file beside files reads the union, each file once",
			!run.isError && run.says(ONE) && run.says(TWO) && text::countOf(run.text, "(end of file)") == 2, run.text);
		run = shown({});
		test.check("ft_show with neither file nor files is refused", run.isError, run.text);
		run = shown({{"files", Json::list({"long.txt"})}, {"clip", 1}});
		test.check("ft_show files with clip reads each file and cuts its lines",
			!run.isError && run.says("10:1… [+1B]") && run.says("9:9\n"), run.text);
	}

	void lastLines(testCase& test) {
		writeFiles(test);
		reply run = shown({{"file", "ten.txt"}, {"end", 3}});
		test.check("ft_show end with no start reads lines 1..end",
			!run.isError && run.says("lines 1-3 of 10") && !run.says("4:4"), run.text);
		run = shown({{"reads", Json::list({file("ten.txt", {{"end", 3}})})}});
		test.check("ft_show reads item with end and no start reads lines 1..end",
			!run.isError && run.says("lines 1-3 of 10"), run.text);
		run = mcpSuite::callPipe(Json::list({basedCalls::step("show", {{"file", test.pathOf("ten.txt")}, {"end", 3}})}));
		test.check("ft_pipe show step with end and no start reads lines 1..end",
			!run.isError && run.says("3:3") && !run.says("4:4") && !run.says("9:9"), run.text);
		run = shown({{"file", "long.txt"}, {"last", 2}});
		test.check("ft_show last=N reads the final lines", !run.isError && run.says("40:40") && !run.says("38:38"), run.text);
		run = shown({{"reads", Json::list({file("long.txt", {{"last", 1}}), file("one.php", {{"bytes", "5"}})})}});
		test.check("reads entries take last and bytes",
			!run.isError && run.says("40:40") && run.says("<?php") && !run.says("$one"), run.text);
	}

	void separateReads(testCase& test) {
		writeFiles(test);
		reply run = shown({{"reads", Json::list({file("long.txt", {{"start", 2}, {"end", 3}}),
			file("long.txt", {{"start", 30}, {"end", 31}})})}});
		const Strings parts = text::split("\n----\n", run.text);
		test.check("ft_show reads prints each range in order with a ---- line between", !run.isError && parts.size() == 2
			&& text::contains(parts[0], "2:2") && text::contains(parts[1], "30:30") && !run.says("\n4:4"), run.text);
		run = shown({{"reads", Json::list({file("decl.php", {{"around", "/function alpha/"}}), file("one.php")})}});
		test.check("ft_show reads mixes files and kinds of read",
			!run.isError && run.says("return 1;") && run.says(ONE), run.text);
		run = shown({{"reads", Json::list({file("decl.php", {{"around", "/no such line/"}}), file("one.php")})}});
		test.check("a failed read reports in its place and the other reads still print",
			!run.isError && run.says("reads[0]") && run.says(ONE), run.text);
		run = shown({{"reads", Json::list({file("missing.php")})}});
		test.check("ft_show reads is an error when every read fails", run.isError && run.says("reads[0]"), run.text);
		run = shown({{"reads", Json::list({file("one.php")}).plain()}});
		test.check("ft_show reads accepts the list as a JSON string", !run.isError && run.says(ONE), run.text);
		run = shown({{"start", 2}, {"reads", Json::list({file("two.php")})}});
		test.check("ft_show refuses a range beside reads that applies to no file",
			run.isError && run.says("applies to no file"), run.text);
	}

	// Left out, a misspelled key or a pattern given as a number would read another part than the one asked for.
	void unreadableReads(testCase& test) {
		writeFiles(test);
		reply run = shown({{"reads", Json::list({file("long.txt", {{"line", 7}}), file("one.php")})}});
		test.check("a key that a read does not take is named with those it takes", !run.isError && run.says(ONE)
			&& run.says("reads[0]: a read takes no line; it takes file, start, end, ")
			&& !run.says("40:40"), run.text);
		run = shown({{"reads", Json::list({file("long.txt", {{"start", "x"}})})}});
		test.check("and a start that is no number",
			run.isError && run.says("reads[0]: start is a number, not \"x\""), run.text);
		run = shown({{"reads", Json::list({file("decl.php", {{"map", "false"}, {"start", "2"}, {"end", "3"}})})}});
		test.check("but numbers and booleans may come as text", !run.isError && run.says("2:function alpha")
			&& run.says("lines 2-3 of 4"), run.text);
		for(const std::string pattern : {"around", "from", "to"}) {
			run = shown({{"file", "long.txt"}, {pattern, 7}});
			test.check(pattern + " as a line number is refused, naming start and end", run.isError
				&& run.says(pattern + " is a PCRE, not 7; lines are read by number with start and end"), run.text);
		}
		run = shown({{"files", Json::list({"*.php", 7})}});
		test.check("a file that is no path is named by its place in the call",
			run.isError && run.says("files[1] must be a non-empty path"), run.text);
	}

	void fileBesideReads(testCase& test) {
		writeFiles(test);
		reply run = shown({{"file", "one.php"}, {"reads", Json::list({file("two.php")})}});
		test.check("ft_show merges file beside reads, file first",
			!run.isError && run.says(TWO) && run.text.find(ONE) < run.text.find(TWO), run.text);
		run = shown({{"file", "long.txt"},
			{"reads", Json::list({file(test.pathOf("long.txt"), {{"end", 2}}), file("one.php")})}});
		test.check("a file beside reads that name it adds no read of the whole of it",
			!run.isError && text::startsWith(run.text, "2 reads") && !run.says("\n40:40"), run.text);
	}

	void globs(testCase& test) {
		writeFiles(test);
		reply run = shown({{"file", "*.php"}, {"end", 1}});
		test.check("ft_show reads the files a glob matches",
			!run.isError && text::startsWith(run.text, "3 reads") && run.says("decl.php: lines 1-1 of 4"), run.text);
		run = shown({{"reads", Json::list({file("o*.php"), file("ten.txt", {{"last", 1}})})}});
		test.check("in reads too", !run.isError && run.says("one.php: lines 1-2 of 2") && run.says("10:10"), run.text);
		run = shown({{"file", "*.zzz"}});
		test.check("and says when a glob matches none", run.isError && run.says("no file matches"), run.text);
	}

	// Two versions of one settings file, read in one session.
	void versions(testCase& test) {
		test.write("versions/limits.v1.json", "{\"most\": 1}\n");
		test.write("versions/limits.v2.json", "{\"most\": 2}\n");
		const auto read = [&test](const std::string& name) {
			return mcpCalls::toolCall{"ft_show", Json::object({{"base", test.folder()}, {"file", "versions/" + name}})};
		};
		const Strings texts = mcpCalls::sessionTexts(
			{read("limits.v1.json"), read("limits.v2.json"), read("limits.v2.json")});
		if(texts.size() != 3) test.stop("three reads gave " + Json(texts).plain());
		test.check("a second version read later in the session names the comparison", text::contains(texts[1],
			"note: versions/limits.v1.json, read before, is named alike but for a number;"
			" ft_diff file=versions/limits.v1.json against=versions/limits.v2.json compares the two key by key"),
			Json(texts).plain());
		test.check("once", !text::contains(texts[2], "ft_diff"), Json(texts).plain());
	}

	void hiddenCharacters(testCase& test) {
		writeFiles(test);
		test.write("wide.txt", "\xFF\xFE" + encoding::converted("a\nb\u200Bc\n", "UTF-16LE", "UTF-8").value_or(""));
		reply run = shown({{"files", Json::list({"wide.txt", "one.php"})}});
		test.check("ft_show files names the file each note is about",
			!run.isError && run.says("note: wide.txt: hidden characters: U+200B") && !run.says("one.php: hidden"), run.text);
		test.write("nbsp.txt", "price\u00A0" "10\n");
		run = shown({{"file", "nbsp.txt"}});
		test.check("ft_show notes a no-break space in UTF-8 text as a hidden character",
			!run.isError && run.says("note: hidden characters: U+00A0 NO-BREAK SPACE at 1:6"), run.text);
	}

	const testGroup GROUP("mcp", {{"several files shown", severalFiles},
		{"files shown to a line or from the end", lastLines},
		{"reads of their own", separateReads}, {"reads that cannot be read", unreadableReads},
		{"a file beside reads", fileBesideReads}, {"files shown by a glob", globs},
		{"two versions of a settings file", versions}, {"hidden characters", hiddenCharacters}});
}
