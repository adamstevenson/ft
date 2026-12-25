// Reads too long for one reply: the call that each cut names goes on exactly where the reply ends.
#include "basedCalls.h"
#include "regex.h"

namespace {
	using basedCalls::callInBase;
	using reply = mcpClient::reply;

	const std::string REST_OF_LINE =
		"~note: line (\\d+) was cut to fit in this answer; bytes=\"(\\d+)-(\\d+)\" reads the rest of it~";
	const std::string EURO = "\u20AC";

	std::string ending(const reply& run) {
		return text::part(run.text, -400);
	}

	// Numbers, so that each part of the line is unlike the others.
	std::string longLine() {
		std::string line;
		for(int number = 1; line.size() < 60000; number++) line += std::to_string(number) + " ";
		return line;
	}

	// The part of a line that the reply shows, without its number and without the mark on what is missing.
	std::string shownOf(const reply& run, int number) {
		const std::string pattern = "~^" + std::to_string(number) + ":(.*)… \\[\\+\\S+\\]$~m";
		return regex::first(pattern, run.text).value_or(regex::match{{}, {}})[1];
	}

	void checkRest(testCase& test, const std::string& file, int number, const std::string& line, const reply& run) {
		const std::string label = "line " + std::to_string(number) + " of " + file;
		const std::optional<regex::match> named = regex::first(REST_OF_LINE, run.text);
		test.check(label + " is said to be cut", named && (*named)[1] == std::to_string(number), ending(run));
		if(!named) return;
		const std::string shown = shownOf(run, number);
		const reply rest = callInBase("ft_show", {{"file", file}, {"bytes", (*named)[2] + "-" + (*named)[3]}});
		test.check("and the call named reads the rest of it", !shown.empty() && !rest.isError
			&& rest.says("\n" + line.substr(shown.size())), text::part(rest.text, 0, 300));
	}

	void lastLineCut(testCase& test) {
		const std::string line = longLine();
		test.write("one.txt", line);
		test.write("second.txt", "short\r\n" + line + "\nthird\n");
		reply run = callInBase("ft_show", {{"file", "one.txt"}});
		checkRest(test, "one.txt", 1, line, run);
		test.check("no line after the last is named", !run.says("start="), ending(run));
		run = callInBase("ft_show", {{"file", "second.txt"}, {"start", 2}, {"end", 2}});
		checkRest(test, "second.txt", 2, line, run);
		test.check("nor one after the last asked for", !run.says("start="), ending(run));
		run = callInBase("ft_show", {{"file", "second.txt"}, {"start", 2}});
		checkRest(test, "second.txt", 2, line, run);
		test.check("the lines after a cut one are named beside it",
			run.says("only the lines to 2 fit in this answer; start=3 end=3 reads on"), ending(run));
	}

	// The bytes of a Latin-1 file are counted as those of its UTF-8, which is not what lies in the file.
	void cutInAnotherCharset(testCase& test) {
		test.write("latin.txt", text::repeat("\xE9t\xE9 ", 10) + "\n" + longLine());
		const reply run = callInBase("ft_show", {{"file", "latin.txt"}, {"start", 2}});
		test.check("a line whose bytes cannot be named is still said to be cut",
			run.says("note: line 2 was cut to fit in this answer") && !run.says("start=3"), ending(run));
	}

	void bytesBetweenCharacters(testCase& test) {
		const std::string euros = text::repeat(EURO, 30000);
		for(const std::string before : {"", "a", "ab"}) {
			test.write("euros.txt", before + euros);
			const reply run = callInBase("ft_show", {{"file", "euros.txt"}, {"bytes", "80000"}});
			const std::optional<regex::match> next = regex::first("~bytes=\"((\\d+)-80000)\" reads on~", run.text);
			if(!next) test.stop("the read was not cut: " + ending(run));
			const long long start = text::toInteger((*next)[2]) - 1 - static_cast<long long>(before.size());
			test.same("a cut after \"" + before + "\" lies between two characters", start % 3, 0);
			test.check("and the reply holds no half of one", !run.says("\uFFFD"), ending(run));
		}
		test.write("noise.txt", "a" + text::repeat("\x81", 90000));
		const reply noise = callInBase("ft_show", {{"file", "noise.txt"}, {"bytes", "80000"}});
		const std::optional<regex::match> next = regex::first("~bytes=\"(\\d+)-80000\" reads on~", noise.text);
		test.check("bytes that are no characters are cut where the room ends",
			next && text::toInteger((*next)[1]) > 1000, ending(noise));
	}

	void filesCutAlike(testCase& test) {
		std::string rows = "id,name\n";
		for(int row = 1; row < 3000; row++) rows += std::to_string(row) + ",a name of some length\n";
		for(const std::string file : {"t1.csv", "t2.csv"}) test.write(file, rows);
		const reply run = callInBase("ft_show", {{"files", Json::list({"t1.csv", "t2.csv"})}});
		for(const std::string file : {"t1.csv", "t2.csv"}) {
			test.check(file + ", cut at the line of the other, has its own note",
				run.says("note: " + file + ": only the lines to "), ending(run));
		}
	}

	const testGroup GROUP("mcp", {{"the last line of a read is cut", lastLineCut},
		{"a cut line in another charset", cutInAnotherCharset}, {"bytes cut between characters", bytesBetweenCharacters},
		{"files cut alike", filesCutAlike}});
}
