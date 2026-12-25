// What ft answers about files over 2 MB with many lines, which several threads read a stretch at a time, against
// answers worked out here.
#include "hash.h"
#include "largeTexts.h"
#include "testCase.h"

#include <numeric>

namespace {
	using namespace largeTexts;

	const std::string LOG = "requests.log";

	// Every stretch starts with a line of its own.
	void linesAboutStretches(testCase& test) {
		constexpr std::size_t LINE_BYTES = 1024;
		constexpr std::size_t PER_STRETCH = STRETCH_BYTES / LINE_BYTES;
		Strings lines;
		for(int number = 1; number <= 3072; number++) {
			lines.push_back(text::padRight("line " + std::to_string(number) + " of 3072 ", LINE_BYTES - 1, 'x'));
		}
		test.write("aligned.txt", text::join("\n", lines) + "\n");
		for(const std::size_t last : {PER_STRETCH, 2 * PER_STRETCH, 11 * PER_STRETCH}) {
			const std::string next = std::to_string(last + 1);
			const programAnswer shown = test.ft({"show", "aligned.txt", std::to_string(last), next});
			test.same("show the lines about a stretch, " + std::to_string(last), linesFrom(shown.lines(), 1),
				numbered(lines, last, last + 1));
			const programAnswer found = test.ft({"grep", "--clip", "0", "line " + next + " of", "aligned.txt"});
			test.same("grep the first line of a stretch, " + next, lineAt(found.lines(), 1), next + ":" + lines[last]);
		}
	}

	// The figures of ft stats, without their names.
	Json figuresOf(const programAnswer& answer) {
		Json figures = Json::list();
		for(const std::string& line : linesFrom(answer.lines(), 1, 5)) {
			figures.push(text::toReal(regex::replace(R"(~^\w+\s+~)", "", line)));
		}
		return figures;
	}

	// Count, sum, least, median and most.
	Json figuresOf(std::vector<long long> times) {
		std::sort(times.begin(), times.end());
		const std::size_t half = times.size() / 2;
		const long long sum = std::accumulate(times.begin(), times.end(), 0LL);
		return Json::list({static_cast<double>(times.size()), static_cast<double>(sum),
			static_cast<double>(times.front()), static_cast<double>(times[half - 1] + times[half]) / 2,
			static_cast<double>(times.back())});
	}

	void checkLog(testCase& test, const requestLog& requests, const std::string& log) {
		const programAnswer last = test.ft({"show", "--last", "3", log});
		test.same("show --last of " + log, linesFrom(last.lines(), 1), numbered(requests.lines, 59998, 60000));
		const programAnswer found = test.ft({"grep", "request-59999 ", log});
		test.same("grep near the end of " + log, lineAt(found.lines(), 1), "59999:" + requests.lines[59998]);
		const programAnswer count = test.ft({"grep", "-c", "status=404", log});
		test.same("grep -c of " + log, lineAt(count.lines(), 1), log + ": 20000 matching lines");
		const programAnswer filtered = test.ft({"grep", "-c", "--where", "status=500", R"(request-\d*7 )", log});
		test.same("grep -c with where of " + log, lineAt(filtered.lines(), 1),
			log + ": " + std::to_string(requests.sevens) + " matching lines");
		const programAnswer counts = test.ft({"tally", "--pattern", R"(status=(\d+))", log});
		test.same("tally of " + log, countRows(counts), tallied(requests.statuses));
		const programAnswer figures =
			test.ft({"stats", "--pattern", R"(took (\d+)ms)", "--stats", "count,sum,min,median,max", log});
		test.same("stats of " + log, figuresOf(figures), figuresOf(requests.times));
		const programAnswer missed = test.ft({"grep", "took none", log});
		test.check("grep a line far into " + log, text::startsWith(lineAt(missed.lines(), 1), "45001:"), missed.all());
	}

	void logOfRequests(testCase& test) {
		const requestLog requests;
		test.write(LOG, requests.content());
		checkLog(test, requests, LOG);
	}

	void logWithCrlf(testCase& test) {
		const requestLog requests;
		test.write("requests-crlf.log", requests.contentWithCrlf());
		checkLog(test, requests, "requests-crlf.log");
	}

	// The flag is that of the shell's ulimit, and the options hold the program to it.
	void checkHeld(testCase& test, const std::string& flag, const std::vector<programOptions>& limits) {
		const requestLog requests;
		test.write(LOG, requests.content());
		for(const programOptions& limit : limits) {
			const std::string held = "held to " + std::to_string(limit.addressSpaceKilobytes + limit.dataKilobytes)
				+ " KB by ulimit " + flag;
			const programAnswer count = test.ft({"grep", "-c", "status=404", LOG}, limit);
			test.same("grep " + held, lineAt(count.lines(), 1), LOG + ": 20000 matching lines");
			const programAnswer counts = test.ft({"tally", "--pattern", R"(status=(\d+))", LOG}, limit);
			test.same("tally " + held, countRows(counts), tallied(requests.statuses));
			const programAnswer shown = test.ft({"show", "--last", "1", LOG}, limit);
			test.same("show " + held, lineAt(shown.lines(), 1), "60000:" + requests.lines[59999]);
		}
	}

	void littleData(testCase& test) {
		checkHeld(test, "-d", {{.dataKilobytes = 65536}, {.dataKilobytes = 300000}, {.dataKilobytes = 1000000}});
	}

	void littleAddressSpace(testCase& test) {
		checkHeld(test, "-v",
			{{.addressSpaceKilobytes = 65536}, {.addressSpaceKilobytes = 300000}, {.addressSpaceKilobytes = 1000000}});
	}

	// More values than one stretch holds, each met once: equal counts stand in the order of the values.
	void valuesThatAllDiffer(testCase& test) {
		Strings values;
		for(long long number = 1; number <= 300000; number++) {
			values.push_back("value-" + std::to_string(number * 7919 % 300007));
		}
		test.write("distinct.txt", text::join("\n", values) + "\n");
		const programAnswer first = test.ft({"tally", "--limit", "5", "distinct.txt"});
		std::sort(values.begin(), values.end());
		Strings expected;
		for(const std::string& value : linesFrom(values, 0, 5)) expected.push_back("1 " + value);
		test.same("tally of values that all differ", countRows(first, 5), expected);
	}

	// A read with no range of a large file is its head, whatever its format.
	void readsWithoutRange(testCase& test) {
		const requestLog requests;
		test.write(LOG, requests.content());
		const Strings head = test.ft({"show", LOG}).lines();
		test.same("a large file shown whole is its head", linesFrom(head, 1, 20), numbered(requests.lines, 1, 20));
		test.check("the head says of how many lines", text::contains(head[0], "lines 1-20 of 60000"), head[0]);
		test.check("the head says how to read on", text::contains(lineAt(head, 21), "start/end"), lineAt(head, 21));
		const Strings all = test.ft({"show", "--clip", "0", LOG, "1"}).lines();
		test.same("a range reads every line", linesFrom(all, 1, 60000), numbered(requests.lines, 1, 60000));
	}

	// An edit holds a file twice: as it was and as it becomes.
	void editInLittleMemory(testCase& test) {
		Strings rows;
		for(int number = 1; number <= 2000000; number++) rows.push_back("row " + std::to_string(number) + " of the file");
		test.write("rows.txt", text::join("\n", rows) + "\n");
		const std::string payload = "@@ft-0123456789ab@@ replace\nrow 1000000 of the file\n@@ft-0123456789ab@@ with\n"
			"row 1000000 of the edited file\n@@ft-0123456789ab@@\n";
		test.answers("batch edits a large file",
			test.ft({"batch", "rows.txt"}, {.input = payload, .addressSpaceKilobytes = 130000}), 0,
			"ft batch: 1 edit(s) applied to ");
		rows[999999] = "row 1000000 of the edited file";
		test.same("batch leaves the rest as it was", hash::ofText(test.read("rows.txt"), "md5"),
			hash::ofText(text::join("\n", rows) + "\n", "md5"));
	}

	const testGroup GROUP("largeFiles", {{"lines about a stretch", linesAboutStretches}, {"a log", logOfRequests},
		{"a log with CRLF", logWithCrlf}, {"little data memory", littleData}, {"little address space", littleAddressSpace},
		{"values that all differ", valuesThatAllDiffer}, {"reads without a range", readsWithoutRange},
		{"an edit in little memory", editInLittleMemory}});
}
