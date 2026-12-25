// ft stats and ft tally: numbers and values taken from lines, and counted.
#include "answerWords.h"
#include "regex.h"
#include "testCase.h"

namespace {
	using namespace answerWords;

	// Whether a line of the answer holds a statistic, its value written as a pattern.
	bool gives(const programAnswer& answer, const std::string& name, const std::string& value) {
		return regex::matches("~^" + name + "\\s+" + value + "$~m", answer.output);
	}

	// Whether a line counts the value so many times.
	bool counts(const programAnswer& answer, int times, const std::string& value) {
		return regex::matches("~^\\s+" + std::to_string(times) + "  " + value + "$~m", answer.output);
	}

	void statistics(testCase& test) {
		test.write("nums.txt", "3\n1\n2\n10\n");
		const programAnswer usual = test.ft({"stats", "nums.txt"});
		test.check("stats prints count, sum, mean, min, median and max of the first number on each line", usual.exit == 0
			&& gives(usual, "count", "4") && gives(usual, "sum", "16") && gives(usual, "mean", "4") && gives(usual, "min", "1")
			&& gives(usual, "median", "2\\.5") && gives(usual, "max", "10"), usual.all());

		test.write("timing.log", "email 1 took 40s\nnoise line\nemail 2 took 50s\nemail 3 took 60s\n");
		const programAnswer captured = test.ft({"stats", "--pattern", "took (\\d+)s", "timing.log"});
		test.check("stats --pattern takes the capture group, skips lines it does not match and says how many it used",
			gives(captured, "sum", "150") && gives(captured, "mean", "50") && captured.says("3 numbers from 4 lines"),
			captured.all());
		const programAnswer chosen = test.ft({"stats", "--stats", "p90,stddev", "nums.txt"});
		test.check("stats --stats prints only the statistics asked for, percentiles included", gives(chosen, "p90", "7\\.9")
			&& gives(chosen, "stddev", "3\\.54") && !regex::matches("~^count~m", chosen.output), chosen.all());
		const programAnswer unknown = test.ft({"stats", "--stats", "average", "nums.txt"});
		test.check("stats names an unknown statistic and the ones it knows", unknown.exit == 1
			&& hasAll(unknown.errors, {"average", "mean"}), unknown.all());
		const programAnswer given = test.ft({"stats", "--numbers"}, {.input = "5\n7\n"});
		test.check("stats --numbers reads one number per stdin line", gives(given, "sum", "12") && gives(given, "mean", "6"),
			given.all());
		const programAnswer none = test.ft({"stats", "--pattern", "none(\\d+)", "nums.txt"});
		test.check("stats exits 2 when no line holds a number", none.exit == 2, none.all());
	}

	void tallies(testCase& test) {
		test.write("words.txt", "b\na\nb\nc\nb\na\n");
		const programAnswer lines = test.ft({"tally", "words.txt"});
		test.check("tally counts each line, most frequent first, like sort | uniq -c | sort -rn",
			regex::matches(R"(~^\s+3  b\n\s+2  a\n\s+1  c$~m)", lines.output) && lines.says("6 values from 6 lines, 3 distinct"),
			lines.all());
		test.write("status.log", "GET / status=200\nGET /a status=404\nnoise\nGET /b status=200 retry status=500\n");
		const programAnswer first = test.ft({"tally", "--pattern", "status=(\\d+)", "status.log"});
		test.check("tally --pattern counts the capture group of the first match and skips other lines",
			counts(first, 2, "200") && counts(first, 1, "404") && !first.says("500"), first.all());
		const programAnswer every = test.ft({"tally", "--all", "--pattern", "status=(\\d+)", "status.log"});
		test.check("tally --all counts every match on a line, like grep -o", counts(every, 1, "500"), every.all());
		const programAnswer sorted = test.ft({"tally", "--sort", "value", "words.txt"});
		test.check("tally --sort value lists the values alphabetically",
			regex::matches(R"(~  a\n.*  b\n.*  c$~s)", sorted.output), sorted.all());
		const programAnswer limited = test.ft({"tally", "--min", "2", "--limit", "1", "words.txt"});
		test.check("tally --min keeps the repeats and --limit says how many more there are", counts(limited, 3, "b")
			&& !limited.says("  a") && limited.says("1 more"), limited.all());
		test.write("case.txt", "Apple\napple\nAPPLE\npear\n");
		const programAnswer folded = test.ft({"tally", "-i", "case.txt"});
		test.check("tally -i counts values that differ only in case as one", counts(folded, 3, "apple"), folded.all());
		const programAnswer none = test.ft({"tally", "--pattern", "zzz(\\d)", "words.txt"});
		test.check("tally exits 2 when nothing matches", none.exit == 2, none.all());
	}

	const testGroup GROUP("unit", {{"stats", statistics}, {"tally", tallies}});
}
