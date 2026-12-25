// What one reply holds: what is cut of a long answer, how the reply says so, and what still gets all of it.
#include "basedCalls.h"
#include "hash.h"
#include "regex.h"

namespace {
	using basedCalls::callInBase;
	using basedCalls::pipeInBase;
	using basedCalls::step;
	using reply = mcpClient::reply;

	constexpr std::size_t MOST_BYTES = 40500;

	bool fits(const reply& run) {
		return run.text.size() <= MOST_BYTES;
	}

	std::string ending(const reply& run) {
		return text::part(run.text, -700);
	}

	// 1500 functions of uneven lengths, as blocks that are alike would fold and fit, and two small files.
	void writeFiles(testCase& test) {
		std::string code = "<?php\n";
		for(int number = 1; number <= 1500; number++) {
			const std::string digits = hash::ofText(std::to_string(number), "md5").substr(0, 4);
			const std::string sum = text::repeat("1 + ", 3 + std::stol(digits, nullptr, 16) % 19) + std::to_string(number);
			code += "function made" + std::to_string(number) + "() {\n\treturn " + sum + ";\n}\n";
		}
		test.write("large.php", code);
		test.write("one.php", "<?php\n$one = 1;\n");
		test.write("two.php", "<?php\n$two = 2;\n");
	}

	void largeBesideSmall(testCase& test) {
		writeFiles(test);
		const reply run = callInBase("ft_show", {{"files", Json::list({"large.php", "one.php", "two.php"})}});
		test.check("small files beside a large one are shown whole",
			!run.isError && fits(run) && run.says("$one = 1;") && run.says("$two = 2;"), ending(run));
		long long cutAfter = 0;
		long long continuesAt = 0;
		const std::string readsOn = "~note: large\\.php: only the lines to (\\d+) fit in this answer; start=(\\d+) reads on~";
		if(const auto cut = regex::first(readsOn, run.text)) {
			cutAfter = text::toInteger((*cut)[1]);
			continuesAt = text::toInteger((*cut)[2]);
		}
		test.check("and its first part with the call that reads on", cutAfter > 300 && continuesAt == cutAfter + 1
			&& run.says("large.php: lines 1-" + std::to_string(cutAfter) + " of 4501"), ending(run));
		test.check("and the declarations below it",
			run.says("\ndeclarations further down:\n") && run.says("more; map=true lists them all"), ending(run));
	}

	void longRanges(testCase& test) {
		writeFiles(test);
		const auto range = [](int start, int end) {
			return Json::object({{"file", "large.php"}, {"start", start}, {"end", end}});
		};
		reply run = callInBase("ft_show",
			{{"reads", Json::list({Json::object({{"file", "large.php"}}), range(3000, 3300)})}});
		test.check("a range asked for comes before a whole file",
			!run.isError && fits(run) && run.says("large.php: lines 3000-3300 of 4501"), ending(run));
		run = callInBase("ft_show", range(2, 4000));
		test.check("one too long for a reply names the rest of it",
			!run.isError && fits(run) && regex::matches("~start=\\d+ end=4000 reads on$~", run.text), ending(run));
		run = callInBase("ft_show",
			{{"hex", true}, {"reads", Json::list({range(1, 600), range(601, 1200), range(1201, 1800), range(1801, 2400)})}});
		test.check("hex dumps too long for a reply are cut alike and name the bytes that follow", !run.isError && fits(run)
			&& text::countOf(run.text, "only these bytes fit in this answer; bytes=\"") == 4 && !run.says("more bytes; bytes="),
			ending(run));
	}

	void longSearches(testCase& test) {
		writeFiles(test);
		const Json search = Json::object({{"pattern", "return"}, {"files", Json::list({"large.php"})}, {"limit", 1500}});
		reply run = callInBase("ft_grep", search);
		test.check("a search too long for a reply says how much of it is shown", !run.isError && fits(run)
			&& regex::matches("~note: only the first \\d+ of 1500 lines fit in one answer~", run.text), ending(run));
		run = pipeInBase({step("show", {{"file", "large.php"}}), step("grep").with(search),
			step("show", {{"file", "one.php"}})});
		test.check("the segments of a pipe share one reply", !run.isError && fits(run) && run.says("$one = 1;")
			&& run.says("fit in this answer; start=") && run.says(" lines fit in one answer"), ending(run));
	}

	void wholeForOthers(testCase& test) {
		writeFiles(test);
		reply run = pipeInBase({step("show", {{"file", "large.php"}}),
			step("tally", {{"pipe", "text"}, {"pattern", "^(function)"}})});
		test.check("a step still hands on all of a file", !run.isError && run.says("1500 values from 4501 lines"), run.text);
		run = callInBase("ft_show", {{"file", "large.php"}, {"filter", "made1500"}});
		test.check("and a filter sifts all of it", !run.isError && run.says("function made1500()"), run.text);
		run = callInBase("ft_show", {{"file", "large.php"}, {"filter", "return"}});
		test.check("a filtered reply too long for one answer still ends with what the filter kept",
			fits(run) && regex::matches(
			"~\\nnote: only the first \\d+ of 1500 lines fit in one answer[^\\n]*\\nfilter kept 1500 of 4501 lines$~", run.text),
			ending(run));
	}

	std::string numbered(int number) {
		return text::format("reads/%03d.txt", number);
	}

	// So many files of forty lines.
	void writeNumbered(testCase& test, int files) {
		const std::string fortyLines = text::repeat("a line of forty bytes, less its line end\n", 40);
		for(int number = 1; number <= files; number++) test.write(numbered(number), fortyLines);
	}

	void manyReads(testCase& test) {
		writeNumbered(test, 300);
		const reply run = callInBase("ft_show", {{"files", Json::list({"reads/*.txt"})}});
		long long shown = 0;
		if(const auto cut = regex::first("~\\nnote: only the first (\\d+) of 300 reads fit in one answer~", run.text)) {
			shown = text::toInteger((*cut)[1]);
		}
		test.check("more reads than one answer holds: the first ones, and how many", !run.isError && fits(run)
			&& text::startsWith(run.text, "300 reads") && shown >= 50
			&& run.says("\n" + numbered(static_cast<int>(shown)) + ": lines 1-"), ending(run));
	}

	void manySegments(testCase& test) {
		writeNumbered(test, 200);
		Json steps = Json::list();
		for(int number = 1; number <= 200; number++) steps.push(step("show", {{"file", numbered(number)}}));
		const reply run = callInBase("ft_pipe", {{"steps", steps}});
		test.check("and so for the segments of a pipe", !run.isError && fits(run)
			&& text::startsWith(run.text, "200 segments: 200 answered")
			&& regex::matches("~\\nnote: only the first \\d+ of 200 segments fit in one answer~", run.text), ending(run));
	}

	void manyErrors(testCase& test) {
		writeFiles(test);
		constexpr int MISSING = 300;
		Json missing = Json::list();
		Json edits = Json::object();
		const Json edit = Json::object({{"op", "replace"}, {"anchor", "x"}, {"with", "y"}});
		for(int number = 1; number <= MISSING; number++) {
			const std::string name = "nowhere/a-file-with-a-rather-long-name-that-is-not-there-"
				+ std::to_string(number) + ".txt";
			missing.push(name);
			edits[name] = Json::list({edit});
		}
		reply run = callInBase("ft_show", {{"files", missing}});
		test.check("errors too long for one answer are cut to the first ones", run.isError && fits(run)
			&& run.says("name-that-is-not-there-1.txt")
			&& regex::matches("~\\nnote: only the first \\d+ of 600 lines fit in one answer~", run.text), ending(run));

		Json oneAndMissing = Json::list({"one.php"});
		for(const Json& name : missing.items()) oneAndMissing.push(name);
		run = callInBase("ft_show", {{"files", oneAndMissing}});
		test.check("also beside a file that was read", !run.isError && fits(run)
			&& text::startsWith(run.text, "301 reads, 300 could not be read") && run.says("$one = 1;"), ending(run));

		run = callInBase("ft_batch", edits);
		const Json report = Json::parse(run.text.substr(0, run.text.find('\n'))).value;
		const std::size_t told = report["failed"].size();
		test.check("a refused batch too long for one answer keeps a report that parses", run.isError && fits(run)
			&& report["status"] == "failure" && told >= 20
			&& run.says("\nnote: failed shows the first " + std::to_string(told) + " of its 300 files"), ending(run));
	}

	const testGroup GROUP("mcp", {{"a large file beside small ones", largeBesideSmall},
		{"ranges too long for a reply", longRanges},
		{"searches too long for a reply", longSearches}, {"steps and filters get all of a file", wholeForOthers},
		{"more reads than a reply holds", manyReads}, {"more segments than a reply holds", manySegments},
		{"more errors than a reply holds", manyErrors}});
}
