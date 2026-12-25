// What ft answers about lines longer than what a thread reads at a time, which it holds once or not at all.
#include "largeTexts.h"
#include "testCase.h"

#include <cmath>

namespace {
	using namespace largeTexts;

	// A line of over 256KB is cut unless its bytes or a clip are asked for.
	void checkCutLine(testCase& test, const requestLog& requests, const std::string& log) {
		const std::string& line = requests.lines[requestLog::LONG];
		const long long kilobytesLeft = std::lround(static_cast<double>(line.size() - 300) / 1024);
		const Strings shown = test.ft({"show", log, "30000", "30002"}).lines();
		const Strings expected = {"30000:" + requests.lines[29999],
			"30001:" + line.substr(0, 300) + CUT + std::to_string(kilobytesLeft) + "KB]", "30002:" + requests.lines[30001]};
		test.same("show cuts the long line of " + log, linesFrom(shown, 1, 3), expected);
		test.check("show says how to read the rest of " + log, text::contains(lineAt(shown, 4), "bytes="), lineAt(shown, 4));
		const Strings whole = test.ft({"show", "--clip", "0", log, "30001", "30001"}).lines();
		test.same("show --clip 0 of the long line of " + log, lineAt(whole, 1), "30001:" + line);
		const Strings wide = test.ft({"show", "--clip", "1000000", log, "30001", "30001"}).lines();
		test.check("show --clip of most of the long line of " + log,
			text::startsWith(lineAt(wide, 1), "30001:" + line.substr(0, 1000000) + CUT), lineAt(wide, 1));
	}

	void longLineOfLog(testCase& test) {
		const requestLog requests;
		test.write("requests.log", requests.content());
		checkCutLine(test, requests, "requests.log");
	}

	void longLineWithCrlf(testCase& test) {
		const requestLog requests;
		test.write("requests-crlf.log", requests.contentWithCrlf());
		checkCutLine(test, requests, "requests-crlf.log");
	}

	// One line of about 44 MB, which a search holds once and a read of a part of it not at all.
	const std::string ONE_LINE = "one-line.txt";
	const programOptions FOR_READ = {.addressSpaceKilobytes = 65536};
	const programOptions FOR_SEARCH = {.addressSpaceKilobytes = 100000};

	std::string oneLine() {
		constexpr long long TIMES = 1310720;
		return text::repeat("\u00E9 one long line ", TIMES) + "NEEDLE" + text::repeat(" of many words \u00FC", TIMES);
	}

	void readsOfOneLine(testCase& test) {
		const std::string line = oneLine();
		test.write(ONE_LINE, line);
		const Strings head = test.ft({"show", ONE_LINE}, FOR_READ).lines();
		test.same("show the head of one long line", head[0], "one-line.txt: lines 1-1 of 1 (end of file), no final newline");
		test.check("show cuts one long line",
			text::startsWith(lineAt(head, 1), "1:\u00E9 one long line \u00E9 one"), lineAt(head, 1));
		const Strings end = test.ft({"show", "--bytes", "-20", ONE_LINE}, FOR_READ).lines();
		test.same("show the last bytes of one long line", lineAt(end, 1), text::part(line, -20));
	}

	void searchesOfOneLine(testCase& test) {
		test.write(ONE_LINE, oneLine());
		const programAnswer found = test.ft({"grep", "--clip", "10", "NEEDLE", ONE_LINE}, FOR_SEARCH);
		test.check("grep one long line", text::contains(lineAt(found.lines(), 1), "ong line NEEDLE of many"), found.all());
		const programAnswer missing = test.ft({"grep", "not there", ONE_LINE}, FOR_SEARCH);
		test.check("grep one long line for what it lacks", text::startsWith(missing.all(), "no match"), missing.all());
		const Strings wide = test.ft({"grep", "--clip", "100000", "NEEDLE", ONE_LINE}).lines();
		test.check("grep keeps as much of a long line as asked for", lineAt(wide, 1).size() > 200000, lineAt(wide, 1));
		const programAnswer counts = test.ft({"tally", "--pattern", R"((NEED\w+))", ONE_LINE}, FOR_SEARCH);
		test.same("tally one long line", countRows(counts), Strings{"1 NEEDLE"});
	}

	void clippedMatches(testCase& test) {
		test.write(ONE_LINE, oneLine());
		const std::vector<std::pair<std::string, Strings>> searches = {
			{"grep of a long line full of matches", {"grep", "many", ONE_LINE}},
			{"grep -v of a long line", {"grep", "-v", "zz", ONE_LINE}},
			{"grep of a match that is most of a long line", {"grep", "NEEDLE.*", ONE_LINE}},
		};
		for(const auto& [what, search] : searches) {
			const std::string shown = lineAt(test.ft(search, FOR_SEARCH).lines(), 1);
			test.check(what + " is clipped", shown.size() < 70000 && text::contains(shown, "[clipped "), shown);
		}
	}

	// What the header tells of a file is found wherever in a long line it stands.
	void keyInLongLine(testCase& test) {
		// Written in two parts, so that no search for keys takes this file for one that holds a key.
		const std::string key = "AKIA" "Q3EGRX7ZP2LMN4VT";
		const std::vector<std::pair<std::string, long long>> places = {{"in the line", 1600000},
			{"where two stretches meet", 6 * static_cast<long long>(STRETCH_BYTES) - 10}};
		for(const auto& [where, offset] : places) {
			test.write("key.txt", "first\n" + text::repeat("x ", offset / 2) + key + text::repeat(" y", 1000000) + "\n");
			const Strings shown = test.ft({"show", "--facts", "key.txt", "1", "1"}).lines();
			test.check("show names the key " + where, text::contains(shown[0], "AWS"), shown[0]);
		}
	}

	void decodedPart(testCase& test) {
		const std::string half = text::repeat("plain ", 400000);
		test.write("latin.txt", half + "caf\xE9 " + half + "\n");
		// The range counts bytes of the decoded text, where é has two: the five bytes are c, a, f and é.
		const Strings shown = test.ft({"show", "--bytes", "2400001-2400005", "latin.txt"}).lines();
		test.same("show decodes a long line that is not UTF-8", lineAt(shown, 1), "caf\u00E9");
	}

	const testGroup GROUP("largeFiles", {{"the long line of a log", longLineOfLog},
		{"the long line of a log with CRLF", longLineWithCrlf}, {"reads of one line", readsOfOneLine},
		{"searches of one line", searchesOfOneLine}, {"clipped matches", clippedMatches},
		{"a key in a long line", keyInLongLine}, {"a part of a line that is not UTF-8", decodedPart}});
}
