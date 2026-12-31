// Answers cut to fit one reply: from what the read held and not from the file as it is by then, and with every part of
// them counted.
#include "basedCalls.h"
#include "hash.h"
#include "regex.h"
#include "testArchives.h"

namespace {
	using basedCalls::callInBase;
	using basedCalls::pipeInBase;
	using basedCalls::step;
	using reply = mcpClient::reply;

	constexpr std::size_t MOST_BYTES = 40500;
	const std::string LINES_CUT = "~note: [^\\n]*only the lines to (\\d+) fit in this answer; start=(\\d+) reads on~";

	bool fits(const reply& run) {
		return run.text.size() <= MOST_BYTES;
	}

	// How long the reply is, its beginning and its end.
	std::string outline(const reply& run) {
		return std::to_string(run.text.size()) + " bytes: " + text::part(run.text, 0, 300) + "\n[...]\n"
			+ text::part(run.text, -500);
	}

	// Lines of uneven lengths, as lines that are alike would be folded and fit.
	std::string unevenLines(const std::string& word, int count) {
		std::string lines;
		for(int number = 1; number <= count; number++) {
			const std::string digits = hash::ofText(std::to_string(number), "md5").substr(0, 4);
			lines += word + std::to_string(number) + text::repeat(" more", 3 + std::stol(digits, nullptr, 16) % 19) + "\n";
		}
		return lines;
	}

	// The last line a cut read shows, 0 for one that is not cut.
	long long lastShown(const reply& run) {
		const std::optional<regex::match> cut = regex::first(LINES_CUT, run.text);
		if(!cut || text::toInteger((*cut)[2]) != text::toInteger((*cut)[1]) + 1) return 0;
		return text::toInteger((*cut)[1]);
	}

	void checkLines(testCase& test, const std::string& label, const reply& run) {
		const long long last = lastShown(run);
		const std::string number = std::to_string(last);
		test.check(label, !run.isError && fits(run) && last > 100 && last < 2000
			&& run.says("big.txt: lines 1-" + number + " of 2000\n1:kept1 ") && run.says("\n" + number + ":kept" + number + " ")
			&& !run.says("\n" + std::to_string(last + 1) + ":"), outline(run));
	}

	void changedAfterTheRead(testCase& test) {
		const std::string kept = unevenLines("kept", 2000);
		test.write("big.txt", kept);
		test.write("other.txt", unevenLines("other", 2000));
		const Json show = step("show", {{"file", "big.txt"}});
		checkLines(test, "a long read shows its first lines and no end of the file", pipeInBase({show, step("git_status")}));
		checkLines(test, "a file moved after it was read is shown as it was read",
			pipeInBase({show, step("mv", {{"from", "big.txt"}, {"to", "old.txt"}})}));
		test.same("and the move is done", test.read("old.txt") == kept, true);
		test.write("big.txt", kept);
		checkLines(test, "and so is one written over",
			pipeInBase({show, step("cp", {{"from", "other.txt"}, {"to", "big.txt"}, {"force", true}})}));
	}

	void partsOfAMovedFile(testCase& test) {
		const std::string content = unevenLines("kept", 2000);
		test.write("big.txt", content);
		reply run = pipeInBase({step("show", {{"file", "big.txt"}, {"bytes", "11-60010"}}),
			step("mv", {{"from", "big.txt"}, {"to", "old.txt"}})});
		std::optional<regex::match> next = regex::first("~bytes=\"(\\d+)-60010\" reads on~", run.text);
		if(!next) test.stop("the bytes were not cut: " + outline(run));
		const long long end = text::toInteger((*next)[1]) - 1;
		test.check("bytes of a moved file are those that were read", !run.isError && fits(run)
			&& run.says("big.txt: bytes 11-" + std::to_string(end) + " of " + std::to_string(content.size()))
			&& run.says(text::trim(content.substr(10, static_cast<std::size_t>(end) - 10))), outline(run));

		const Json dump = step("show", {{"file", "old.txt"}, {"hex", true}});
		run = pipeInBase({dump, dump, dump, step("mv", {{"from", "old.txt"}, {"to", "big.txt"}})});
		next = regex::first("~bytes=\"(\\d+)-" + std::to_string(content.size()) + "\" reads on~", run.text);
		if(!next) test.stop("the dump was not cut: " + outline(run));
		const long long dumped = text::toInteger((*next)[1]) - 1;
		test.check("a hex dump is cut after a whole row", !run.isError && fits(run) && dumped % 16 == 0 && dumped < 4096
			&& run.says("hex of bytes 1-" + std::to_string(dumped) + " of ")
			&& run.says("\n" + text::format("%08llx  ", dumped - 16)) && !run.says(text::format("%08llx  ", dumped)),
			outline(run));
	}

	void longLineOfAMovedFile(testCase& test) {
		std::string line;
		for(int number = 1; line.size() < 60000; number++) line += std::to_string(number) + " ";
		test.write("one.txt", line + "\nsecond\n");
		const reply run = pipeInBase({step("show", {{"file", "one.txt"}}),
			step("mv", {{"from", "one.txt"}, {"to", "old.txt"}})});
		const std::optional<regex::match> shown = regex::first("~\\n1:(.*)… \\[\\+(\\d+)KB\\]\\n~", run.text);
		test.check("a first line too long is cut with the mark on what is missing", !run.isError && fits(run) && shown
			&& (*shown)[1].size() > 30000 && text::startsWith(line, (*shown)[1])
			&& text::toInteger((*shown)[2]) == static_cast<long long>((line.size() - (*shown)[1].size() + 512) / 1024),
			outline(run));
		test.check("and said to be", run.says("line 1 was cut to fit in this answer") && run.says("start=2 reads on"),
			outline(run));
	}

	// Eight logs whose stored size is small and whose text is not.
	void compressedPreviews(testCase& test) {
		const std::string content = unevenLines(text::repeat("a long line ", 400), 500);
		const std::string packed = testArchives::gzip(content);
		Json names = Json::list();
		for(int number = 1; number <= 8; number++) {
			const std::string name = "log" + std::to_string(number) + ".log.gz";
			test.write(name, packed);
			names.push(name);
		}
		reply run = callInBase("ft_show", {{"files", names}});
		test.check("previews of compressed logs keep their short lines", !run.isError && fits(run)
			&& run.says("each cut to 300 bytes") && run.says("log8.log.gz: lines 1-")
			&& !regex::matches("~^\\d+:.{400}~m", run.text), outline(run));

		// Cut a little by the call, and again by the eighth of the reply that each file gets.
		run = callInBase("ft_show", {{"files", names}, {"clip", 4790}, {"start", 1}, {"end", 3}});
		const std::optional<regex::match> twice = regex::first("~^1:(.*)… \\[\\+(\\d+)B\\]$~m", run.text);
		test.check("a line cut twice has one mark, on all that is missing", !run.isError && fits(run) && twice
			&& !text::contains((*twice)[1], "[+")
			&& (*twice)[1].size() + static_cast<std::size_t>(text::toInteger((*twice)[2])) == content.find('\n'),
			outline(run));
	}

	void decodedLines(testCase& test) {
		test.write("latin.txt", text::repeat("\xE9t\xE9 ", 10) + "\n" + text::repeat("0123456789", 6000) + "\n");
		const reply run = callInBase("ft_show", {{"file", "latin.txt"}, {"start", 2}});
		test.check("no bytes are named in a file whose text is decoded, as they are counted otherwise there", !run.isError
			&& run.says("line 2 was cut to fit in this answer") && !run.says("bytes=\""), outline(run));
	}

	std::string table() {
		std::string rows;
		for(int column = 1; column <= 12; column++) rows += "a_column_with_a_rather_long_name_" + std::to_string(column) + ",";
		rows += "last\n";
		for(int row = 1; row <= 30; row++) rows += text::repeat(std::to_string(row) + ",", 12) + "end\n";
		return rows;
	}

	void notesCounted(testCase& test) {
		Json tables = Json::list();
		Json mixed = Json::list();
		for(int number = 1; number <= 66; number++) {
			const std::string name = "table" + std::to_string(number);
			test.write(name + ".csv", table());
			test.write(name + ".txt", unevenLines("text", 60));
			tables.push(name + ".csv");
			mixed.push(name + ".csv");
			mixed.push(name + ".txt");
		}
		reply run = callInBase("ft_show", {{"files", tables}});
		test.check("the notes of many files are counted", !run.isError && fits(run)
			&& regex::matches("~\\nnote: only the first \\d\\d of 66 reads fit in one answer~", run.text), outline(run));
		run = callInBase("ft_show", {{"files", mixed}});
		test.check("also beside files that have none", !run.isError && fits(run)
			&& regex::matches("~\\nnote: only the first \\d\\d of 132 reads fit in one answer~", run.text), outline(run));
	}

	// A read refused with its pattern, which holds a comment of that text.
	reply refusedBeside(const std::string& comment) {
		const Json refused = Json::object({{"file", "one.txt"}, {"around", "/absent(?#" + comment + ")/"}});
		return callInBase("ft_show", {{"reads", Json::list({Json::object({{"file", "one.txt"}}), refused})}});
	}

	void longVerdicts(testCase& test) {
		test.write("one.txt", "the only line\n");
		reply run = refusedBeside(text::repeat("\u20AC", 20000));
		test.check("a verdict too long for the reply is cut between two characters", !run.isError && fits(run)
			&& run.says("1:the only line") && run.says("no line matching /absent") && !run.says("\uFFFD")
			&& regex::matches("~only the first \\d{5} of \\d{5} bytes fit in one answer~", run.text), outline(run));
		run = refusedBeside(text::repeat("a line of the comment\n", 3000));
		test.check("or at the end of a line", !run.isError && fits(run) && run.says("1:the only line")
			&& run.says("a line of the comment\nnote: ")
			&& regex::matches("~only the first \\d+ of 3001 lines fit in one answer~", run.text), outline(run));
	}

	std::string codeBelow(std::size_t firstLine) {
		std::string code = "<?php //" + text::repeat("x", static_cast<long long>(firstLine)) + "\n";
		for(int number = 1; number <= 1500; number++) {
			code += "function aFunctionOfALongName" + std::to_string(number) + "() {\n}\n";
		}
		return code;
	}

	void declarationsInWhatIsLeft(testCase& test) {
		test.write("full.php", codeBelow(45000));
		reply run = callInBase("ft_show", {{"file", "full.php"}});
		test.check("declarations are not added to a first line that fills the reply", !run.isError && fits(run)
			&& run.says("line 1 was cut to fit in this answer") && !run.says("declarations further down"), outline(run));
		test.write("part.php", codeBelow(30000));
		run = callInBase("ft_show", {{"file", "part.php"}});
		test.check("and get what a shorter one leaves", !run.isError && fits(run)
			&& run.says("\ndeclarations further down:\n") && run.says("more; map=true lists them all"), outline(run));
	}

	// The header tells the levels of the lines shown, as it does for a range.
	void levelsOfTheLinesShown(testCase& test) {
		std::string log;
		for(int number = 1; number <= 1500; number++) {
			std::string level = "INFO";
			if(number == 5 || number == 1490) level = "ERROR";
			log += text::format("2026-12-01T03:%02d:%02dZ ", number / 60, number % 60) + level + " "
				+ text::part(unevenLines("event ", 1), 0, 10) + hash::ofText(std::to_string(number), "md5") + "\n";
		}
		test.write("app.log", log);
		const reply run = callInBase("ft_show", {{"file", "app.log"}});
		const long long last = lastShown(run);
		test.check("the header of a cut log counts the levels of the lines shown", !run.isError && fits(run) && last > 100
			&& run.says("app.log: lines 1-" + std::to_string(last) + " of 1500; 1 ERROR (line 5), "
			+ std::to_string(last - 1) + " INFO\n"), outline(run));
	}

	void namesWithLeadingZeros(testCase& test) {
		for(int number = 1; number <= 80; number++) {
			test.write(text::format("%04d-service.yaml", number),
				"kind: Service\nport: 80\nimage: registry/app:" + std::to_string(number) + "\n");
		}
		const reply run = callInBase("ft_grep", {{"pattern", "image"}, {"files", Json::list({"*.yaml"})}});
		test.check("a name that begins with zeros is no number of a line", !run.isError
			&& run.says("0007-service.yaml:3:image: registry/app:7") && run.says("0080-service.yaml:3:"), outline(run));
	}

	const testGroup GROUP("mcp", {{"a file changed after it was read", changedAfterTheRead},
		{"parts of a file moved after it was read", partsOfAMovedFile},
		{"a long line of a file moved after it was read", longLineOfAMovedFile},
		{"previews of compressed files that are cut", compressedPreviews},
		{"a cut line of decoded text", decodedLines}, {"notes that take room", notesCounted},
		{"verdicts too long for a reply", longVerdicts}, {"declarations below a long line", declarationsInWhatIsLeft},
		{"levels of a cut log", levelsOfTheLinesShown}, {"file names that begin with zeros", namesWithLeadingZeros}});
}
