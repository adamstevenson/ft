#include "testFormats.h"

#include "orderedMap.h"
#include "regex.h"

#include <algorithm>
#include <unordered_map>

namespace {
	using Failures = std::vector<testFailure>;
	using maybeTally = std::optional<testTally>;

	// "Errors: 2" in a summary line; 0 when the label is not there.
	long long labelled(const std::string& summary, const std::string& label) {
		const std::optional<regex::match> found = regex::first("~\\b" + label + ":\\s*(\\d+)~", summary);
		if(!found) return 0;
		return text::toInteger((*found)[1]);
	}

	// "3 failed" in a summary line; 0 when the word is not there.
	long long counted(const std::string& summary, const std::string& word) {
		const std::optional<regex::match> found = regex::first("~(\\d+) " + word + "\\b~", summary);
		if(!found) return 0;
		return text::toInteger((*found)[1]);
	}

	// The matches of the pattern, one a line: a script may run its tests in several runs, each with a summary.
	std::vector<regex::match> matchesIn(const Strings& lines, const std::string& pattern) {
		std::vector<regex::match> found;
		for(const std::string& line : lines) {
			const std::optional<regex::match> match = regex::first(pattern, line);
			if(match) found.push_back(*match);
		}
		return found;
	}

	// The sum of the numbers in the first group of the matching lines.
	long long summed(const Strings& lines, const std::string& pattern) {
		long long sum = 0;
		for(const regex::match& found : matchesIn(lines, pattern)) sum += text::toInteger(found[1]);
		return sum;
	}

	// The lines of every section: those after a line matching header, up to one matching end.
	Strings sections(const Strings& lines, const std::string& header, const std::string& end) {
		Strings inside;
		bool isInside = false;
		for(const std::string& line : lines) {
			if(regex::matches(header, line)) {
				isInside = true;
				continue;
			}
			if(regex::matches(end, line)) isInside = false;
			if(isInside) inside.push_back(line);
		}
		return inside;
	}

	bool haveSameCounts(const testTally& one, const testTally& other) {
		return one.passed == other.passed && one.failed == other.failed;
	}

	void add(testTally& sum, const testTally& more) {
		sum.passed += more.passed;
		sum.failed += more.failed;
		sum.skipped += more.skipped;
		sum.failures.insert(sum.failures.end(), more.failures.begin(), more.failures.end());
	}

	const std::string NEVER = "~(?!)~";

	// Failures that each start on a line matching start, whose first group is the name, and run to the next start or
	// a line matching stop.
	Failures blocks(const Strings& lines, const std::string& start, const std::string& stop) {
		Failures failures;
		bool isInside = false;
		for(const std::string& line : lines) {
			const std::optional<regex::match> found = regex::first(start, line);
			if(found) {
				failures.push_back({text::trim((*found)[1]), {}});
				isInside = true;
				continue;
			}
			if(regex::matches(stop, line)) isInside = false;
			const std::string detail = text::trim(line);
			if(isInside && !detail.empty()) failures.back().detail.push_back(detail);
		}
		return failures;
	}

	namespace phpunit {
		const std::string ALL_PASSED = "~^OK \\((\\d+) tests?, \\d+ assertions?\\)~";
		const std::string SUMMARY = "~^Tests: (\\d+), Assertions: \\d+(.*)$~";
		const std::string FAILURE_SECTION = "~^There (?:was|were) \\d+ (?:failures?|errors?):$~";
		const std::string ANY_SECTION = "~^(?:There (?:was|were) |FAILURES!|ERRORS!|OK\\b|Tests: )~";
		const std::string ENTRY = "~^\\d+\\) (.+)$~";

		// Numbered entries inside the "There were N failures:" and "errors:" sections; risky and skipped tests are
		// numbered the same way in sections of their own.
		Failures failures(const Strings& lines) {
			return blocks(sections(lines, FAILURE_SECTION, ANY_SECTION), ENTRY, NEVER);
		}

		void addSummary(testTally& tally, const regex::match& summary) {
			const std::string& counts = summary[2];
			const long long failed = labelled(counts, "Errors") + labelled(counts, "Failures");
			const long long skipped = labelled(counts, "Skipped") + labelled(counts, "Incomplete");
			tally.passed += text::toInteger(summary[1]) - failed - skipped;
			tally.failed += failed;
			tally.skipped += skipped;
		}

		maybeTally read(const Strings& lines) {
			testTally tally;
			bool hasSummary = false;
			for(const std::string& line : lines) {
				const std::optional<regex::match> allPassed = regex::first(ALL_PASSED, line);
				const std::optional<regex::match> summary = regex::first(SUMMARY, line);
				if(allPassed) tally.passed += text::toInteger((*allPassed)[1]);
				if(summary) addSummary(tally, *summary);
				hasSummary = hasSummary || allPassed || summary;
			}
			if(!hasSummary) return std::nullopt;
			tally.failures = failures(lines);
			return tally;
		}
	}

	namespace jest {
		const std::string SUMMARY = "~^Tests:\\s+(.*\\d+ total)~";
		// jest marks its warnings with the same sign.
		const std::string FAILURE = "~^\\s*● (?!Console\\b|\\s*Cannot log after|.*\\bWarning:)(.+)$~";
		const std::string STOP = "~^(?:Test Suites:|Tests:|Snapshots:|Time:|Ran all|Summary of all failing)"
			"|^\\s*(?:FAIL|PASS) |^\\s*● ~";
	}

	namespace vitest {
		const std::string SUMMARY = "~^\\s*Tests\\s{2,}(.*)\\(\\d+\\)\\s*$~";
		const std::string FAILURE = "~^\\s*FAIL\\s+(.+)$~";
		const std::string STOP = "~^\\s*(?:⎯|Test Files\\s|Tests\\s{2,}|Start at|Duration)~";
	}

	// jest and vitest: "3 failed | 40 passed | 2 skipped" after a label.
	maybeTally readWordedCounts(const Strings& lines, const std::string& summary, const std::string& failure,
			const std::string& stop) {
		const std::vector<regex::match> summaries = matchesIn(lines, summary);
		if(summaries.empty()) return std::nullopt;
		testTally tally;
		for(const regex::match& found : summaries) {
			const std::string& counts = found[1];
			tally.passed += counted(counts, "passed");
			tally.failed += counted(counts, "failed");
			tally.skipped += counted(counts, "skipped") + counted(counts, "todo");
		}
		tally.failures = blocks(lines, failure, stop);
		return tally;
	}

	maybeTally readJest(const Strings& lines) {
		return readWordedCounts(lines, jest::SUMMARY, jest::FAILURE, jest::STOP);
	}

	maybeTally readVitest(const Strings& lines) {
		return readWordedCounts(lines, vitest::SUMMARY, vitest::FAILURE, vitest::STOP);
	}

	namespace mocha {
		const std::string PASSING = "~^\\s*(\\d+) passing~";
		const std::string FAILING = "~^\\s*(\\d+) failing~";
		const std::string PENDING = "~^\\s*(\\d+) pending~";
		// The entries of the list; the tests of a run after it are numbered further in.
		const std::string FAILURE = "~^ {0,2}\\d+\\) (.+)$~";

		bool endsTitle(const std::string& line) {
			return text::endsWith(line, ":");
		}

		// Mocha prints the outermost suite on the entry's line, then each suite in it and the test's title on a line of
		// its own, up to one that ends in a colon. The name joins them.
		void joinTitle(testFailure& failure) {
			Strings& detail = failure.detail;
			if(!endsTitle(failure.name)) {
				const auto last = std::find_if(detail.begin(), detail.end(), endsTitle);
				if(last == detail.end()) return;
				failure.name += " " + text::join(" ", Strings(detail.begin(), last + 1));
				detail.erase(detail.begin(), last + 1);
			}
			failure.name.pop_back();
		}

		// The numbered entries after "N failing".
		Failures failures(const Strings& lines) {
			Failures failures = blocks(sections(lines, FAILING, PASSING), FAILURE, NEVER);
			for(testFailure& failure : failures) joinTitle(failure);
			return failures;
		}

		maybeTally read(const Strings& lines) {
			if(matchesIn(lines, PASSING).empty()) return std::nullopt;
			return testTally{summed(lines, PASSING), summed(lines, FAILING), summed(lines, PENDING), failures(lines)};
		}
	}

	// The numbers of lines such as "# pass 3", added up by their word.
	orderedMap<std::string, long long> countLines(const Strings& lines, const std::string& pattern) {
		orderedMap<std::string, long long> counts;
		for(const regex::match& found : matchesIn(lines, pattern)) counts[found[1]] += text::toInteger(found[2]);
		return counts;
	}

	const std::string NODE_COUNT = "~^ℹ (pass|fail|cancelled|skipped|todo) (\\d+)$~";

	// node --test's spec reporter: "ℹ pass 3" counts, and a "✖ failing tests:" section at the end.
	maybeTally readNodeSpec(const Strings& lines) {
		static const std::string FAILING_SECTION = "~^✖ failing tests:~";
		static const std::string NEXT_RUN = "~^(?:✔|▶|ℹ) ~";
		static const std::string FAILURE = "~^✖ (.+?)(?: \\([\\d.]+m?s\\))?$~";
		static const std::string STOP = "~^test at ~";
		const orderedMap<std::string, long long> counts = countLines(lines, NODE_COUNT);
		if(!counts.has("pass") || !counts.has("fail")) return std::nullopt;
		return testTally{counts.get("pass"), counts.get("fail") + counts.get("cancelled"),
			counts.get("skipped") + counts.get("todo"),
			blocks(sections(lines, FAILING_SECTION, NEXT_RUN), FAILURE, STOP)};
	}

	// TAP: "ok N - name" and "not ok N - name", each failure followed by an indented YAML block.
	namespace tap {
		const std::string OPENING = "~^\\s*(?:TAP version \\d+|1\\.\\.\\d+\\s*(?:#.*)?$)~";
		const std::string PLAN = "~^(\\s*)1\\.\\.(\\d+)\\s*(?:#.*)?$~";
		const std::string RESULT = "~^(\\s*)(not )?ok\\b\\s*\\d*\\s*(?:- )?(.*)$~";
		const std::string LEFT_OUT = "~(?<!\\\\)#\\s*(?:SKIP|TODO)\\b~i";
		const std::string DECLARED = "~^# (pass|fail|cancelled|skip|todo)(?:ped)?\\s+(\\d+)\\s*$~";
		// Any other # is part of the test's name, and so is one written \#.
		const std::string DIRECTIVE = "~\\s*(?<!\\\\)#\\s*(?:(?:SKIP|TODO)\\b|time=).*$~i";
		const std::string ESCAPED = "~\\\\([#\\\\])~";
		// YAML keys that are bookkeeping, not the failure's message.
		const std::string BOOKKEEPING = "~^(duration_ms|failureType|code|name|type):~";
		const std::string BLOCK_MARK = "~ \\|-?$~";

		bool isLeftOut(const regex::match& result) {
			return regex::matches(LEFT_OUT, result[3]);
		}

		bool isFailure(const regex::match& result) {
			return result.has(2) && !isLeftOut(result);
		}

		std::string testName(const regex::match& result) {
			return text::trim(regex::replace(ESCAPED, "$1", regex::replace(DIRECTIVE, "", result[3])));
		}

		// Each "not ok" that is not a TODO, with the message lines of its YAML block up to the stack.
		Failures failures(const Strings& lines) {
			Failures failures;
			bool isInside = false;
			for(const std::string& line : lines) {
				const std::optional<regex::match> result = regex::first(RESULT, line);
				if(result) {
					isInside = isFailure(*result);
					if(isInside) failures.push_back({testName(*result), {}});
					continue;
				}
				const std::string detail = text::trim(line);
				if(text::startsWith(detail, "stack:") || detail == "...") isInside = false;
				if(!isInside || detail == "---" || detail.empty() || regex::matches(BOOKKEEPING, detail)) continue;
				failures.back().detail.push_back(regex::replace(BLOCK_MARK, "", detail));
			}
			return failures;
		}

		// The matches at the outermost indent, which is their first group; nested ones are of a test's subtests.
		std::vector<regex::match> outermost(const Strings& lines, const std::string& pattern) {
			std::vector<regex::match> matches;
			for(const std::string& line : lines) {
				const std::optional<regex::match> found = regex::first(pattern, line);
				if(!found) continue;
				if(!matches.empty() && (*found)[1].size() < matches[0][1].size()) matches.clear();
				if(matches.empty() || (*found)[1].size() == matches[0][1].size()) matches.push_back(*found);
			}
			return matches;
		}

		// A plan of more tests than gave a result: the run ended before its time.
		void addMissing(testTally& tally, const Strings& lines) {
			const std::vector<regex::match> results = outermost(lines, RESULT);
			const std::vector<regex::match> plans = outermost(lines, PLAN);
			// Without a plan of its own level, a test's subtests say nothing about the whole run.
			if(results.empty() || plans.empty() || plans[0][1].size() != results[0][1].size()) return;
			long long planned = 0;
			for(const regex::match& plan : plans) planned += text::toInteger(plan[2]);
			const long long missing = planned - static_cast<long long>(results.size());
			if(missing <= 0) return;
			tally.failed += missing;
			tally.failures.push_back({std::to_string(missing) + " of the " + std::to_string(planned)
				+ " tests planned did not run", {}});
		}

		maybeTally countResults(const Strings& lines) {
			const std::vector<regex::match> results = outermost(lines, RESULT);
			if(results.empty()) return std::nullopt;
			testTally tally;
			for(const regex::match& result : results) {
				if(isLeftOut(result)) {
					tally.skipped++;
				} else if(isFailure(result)) {
					tally.failed++;
				} else {
					tally.passed++;
				}
			}
			return tally;
		}

		// The "# pass N" and "# fail N" lines node and tape print at the end, else the results counted.
		maybeTally read(const Strings& lines) {
			if(matchesIn(lines, OPENING).empty()) return std::nullopt;
			maybeTally tally = countResults(lines);
			const orderedMap<std::string, long long> declared = countLines(lines, DECLARED);
			if(declared.has("pass") && declared.has("fail")) {
				tally = testTally{declared.get("pass"), declared.get("fail") + declared.get("cancelled"),
					declared.get("skip") + declared.get("todo"), {}};
			}
			if(!tally) return std::nullopt;
			tally->failures = failures(lines);
			addMissing(*tally, lines);
			return tally;
		}
	}

	// Whether two failures of one name are one, printed twice: a message may run on into what follows it in one place.
	bool isSame(const testFailure& one, const testFailure& other) {
		const auto common = static_cast<std::ptrdiff_t>(std::min(one.detail.size(), other.detail.size()));
		return std::equal(one.detail.begin(), one.detail.begin() + common, other.detail.begin());
	}

	// A runner that prints a failure twice (jest's per-file report and closing summary) lists it once.
	Failures unique(const Failures& failures) {
		Failures listed;
		std::unordered_map<std::string, std::vector<std::size_t>> placesByName;
		for(const testFailure& failure : failures) {
			std::vector<std::size_t>& places = placesByName[failure.name];
			const auto same = std::find_if(places.begin(), places.end(), [&](std::size_t place) {
				return isSame(listed[place], failure); });
			if(same == places.end()) {
				places.push_back(listed.size());
				listed.push_back(failure);
			} else if(listed[*same].detail.empty()) {
				listed[*same].detail = failure.detail;
			}
		}
		return listed;
	}

	// This repository's own suites: "FAIL [suite] name" over indented detail, or "FAIL: name — detail", closing on
	// "N passed, M failed".
	namespace house {
		// Its groups are what stands before the counts, and the two counts.
		const std::string SUMMARY = "~^(.*?)(\\d+(?:,\\d{3})*) passed, (\\d+(?:,\\d{3})*) failed~";

		// What the words before a line's counts say of it. "Results" or no word at all stands before the counts of a
		// suite as well as before a total.
		enum class heading { SUITE, EITHER, TOTAL };

		struct summaryLine {
			heading kind;
			testTally counts;
		};

		heading headingOf(const std::string& words) {
			// In "all web tests" the word all stands before the name of a suite.
			static const std::string TOTAL = "~\\b(?:(?:sub-?)?totals?|overall|sum|summary|altogether)\\b"
				"|\\ball(?:\\s+(?:the|\\d+|tests?|suites?|files?|checks?|specs?))*\\W*$"
				"|^\\W*\\d+ suites?\\W*(?:\\d+ (?:tests?|files?)\\W*)?$~i";
			static const std::string NAMELESS = "~^\\W*(?:results?|done|finished|ran)?\\W*(?:\\d+ )?(?:tests?)?\\W*$~i";
			if(regex::matches(TOTAL, words)) return heading::TOTAL;
			if(regex::matches(NAMELESS, words)) return heading::EITHER;
			return heading::SUITE;
		}

		long long countIn(const std::string& written) {
			return text::toInteger(text::replace(",", "", written));
		}

		std::vector<summaryLine> summariesIn(const Strings& lines) {
			std::vector<summaryLine> summaries;
			for(const regex::match& found : matchesIn(lines, SUMMARY)) {
				testTally counts;
				counts.passed = countIn(found[2]);
				counts.failed = countIn(found[3]);
				summaries.push_back({headingOf(found[1]), counts});
			}
			return summaries;
		}

		// Whether the first line is the total of those after it, given the sum of all.
		bool startsWithTotal(const std::vector<summaryLine>& summaries, const testTally& all, std::size_t listed) {
			const summaryLine& first = summaries.front();
			testTally twice = first.counts;
			add(twice, first.counts);
			if(!haveSameCounts(twice, all)) return false;
			if(first.kind == heading::TOTAL) return true;
			return first.kind == heading::EITHER && summaries.size() == 2
				&& static_cast<long long>(listed) <= first.counts.failed;
		}

		// The suites of a run added up, without the lines that hold a sum of others. A line that names a suite is
		// never one, whatever its counts, and one that says neither only at the end, unless the run lists more
		// failures than it has. listed is the number of those. beside is what another runner counted in the same run,
		// which a total may include and the answer does.
		maybeTally counts(const Strings& lines, std::size_t listed, const testTally& beside) {
			const std::vector<summaryLine> summaries = summariesIn(lines);
			if(summaries.empty()) return std::nullopt;
			testTally all = {beside.passed, beside.failed};
			testTally sinceTotal;
			for(const summaryLine& line : summaries) {
				const bool sumsUpAll = haveSameCounts(line.counts, all);
				const bool isTotal = line.kind == heading::TOTAL
					&& (sumsUpAll || haveSameCounts(line.counts, sinceTotal));
				const bool endsTheRun = line.kind == heading::EITHER && &line == &summaries.back() && sumsUpAll
					&& static_cast<long long>(listed) <= line.counts.failed;
				if(isTotal || endsTheRun) {
					sinceTotal = {};
				} else {
					add(all, line.counts);
					add(sinceTotal, line.counts);
				}
			}
			if(startsWithTotal(summaries, all, listed)) return summaries.front().counts;
			return all;
		}

		Failures failures(const Strings& lines) {
			static const std::string SUITE_FAILURE = "~^FAIL (\\[[^\\]]+\\] .+)$~";
			static const std::string PLAIN_FAILURE = "~^FAIL: (.+)$~";
			static const std::string UNINDENTED = "~^\\S~";
			Failures failures = blocks(lines, SUITE_FAILURE, UNINDENTED);
			for(const regex::match& found : matchesIn(lines, PLAIN_FAILURE)) {
				const Strings parts = text::split(" — ", found[1], 2);
				failures.push_back({parts[0], Strings(parts.begin() + 1, parts.end())});
			}
			return unique(failures);
		}

		maybeTally read(const Strings& lines) {
			const Failures listed = failures(lines);
			maybeTally tally = counts(lines, listed.size(), {});
			if(tally) tally->failures = listed;
			return tally;
		}
	}

	struct runnerFormat {
		maybeTally (*read)(const Strings& lines);
		// What the lines with its counts match, and what the first line of a run of it does.
		std::string summary;
		std::string opening;
	};

	const std::vector<runnerFormat> RUNNERS = {
		{phpunit::read, "~^OK \\(\\d+ tests?, |^Tests: \\d+, Assertions: ~",
			"~^PHPUnit \\d|^There (?:was|were) \\d+ (?:failures?|errors?):$~"},
		{readJest, jest::SUMMARY, "~^\\s*(?:(?:FAIL|PASS) |● )~"},
		{readVitest, vitest::SUMMARY, "~^\\s*(?:RUN\\s+v\\d|FAIL\\s|⎯)~"},
		{mocha::read, mocha::PASSING, NEVER},
		{readNodeSpec, NODE_COUNT, "~^(?:✔|▶|✖) ~"},
		{tap::read, "~^(?:TAP version \\d|1\\.\\.\\d|(?:not )?ok\\b|# (?:pass|fail)\\b)~", tap::OPENING},
	};

	// The lines of each of these runners, which all have counts in them, as their patterns for a failure match one
	// another's. What stands between the counts of one and those of the next belongs to the first of them up to where
	// the next one opens, or whole to the next when it has no opening.
	std::vector<Strings> partsOf(const Strings& lines, const std::vector<const runnerFormat*>& runners) {
		std::vector<Strings> parts(runners.size());
		std::optional<std::size_t> current;
		auto start = lines.begin();
		auto counted = lines.begin();
		for(auto line = lines.begin(); line != lines.end(); ++line) {
			const auto runner = std::find_if(runners.begin(), runners.end(),
				[&](const runnerFormat* format) { return regex::matches(format->summary, *line); });
			if(runner == runners.end()) continue;
			const std::size_t place = static_cast<std::size_t>(runner - runners.begin());
			if(current && *current != place) {
				const auto opened = std::find_if(counted, line + 1,
					[&](const std::string& between) { return regex::matches((*runner)->opening, between); });
				auto end = opened;
				if(opened == line + 1) end = counted;
				parts[*current].insert(parts[*current].end(), start, end);
				start = end;
			}
			current = place;
			counted = line + 1;
		}
		if(current) parts[*current].insert(parts[*current].end(), start, lines.end());
		return parts;
	}

	testTally settled(testTally tally) {
		tally.passed = std::max(0LL, tally.passed);
		tally.failures = unique(tally.failures);
		// One that no summary counted is a failure still.
		if(tally.failed == 0) tally.failed = static_cast<long long>(tally.failures.size());
		return tally;
	}

	testTally sumOf(const Strings& lines, const std::vector<const runnerFormat*>& runners) {
		testTally sum;
		const std::vector<Strings> parts = partsOf(lines, runners);
		for(std::size_t place = 0; place < runners.size(); place++) {
			const maybeTally read = runners[place]->read(parts[place]);
			if(!read) continue;
			add(sum, settled(*read));
		}
		return sum;
	}

	// Adds the suites of the house's kind beside these runners once one of them failed. The title of a test may hold
	// such counts too, but it is indented or stands after a mark or an ok.
	void addHouseFailures(testTally& sum, const Strings& lines) {
		static const std::string OWN_LINE = "~^(?!(?:not )?ok\\b)[\\w\\[(]~";
		Strings own;
		for(const std::string& line : lines) {
			if(regex::matches(OWN_LINE, line)) own.push_back(line);
		}
		const Failures listed = house::failures(own);
		const maybeTally all = house::counts(own, listed.size(), sum);
		if(!all) return;
		const testTally house = settled({all->passed - sum.passed, all->failed - sum.failed, 0, listed});
		if(house.failed > 0) add(sum, house);
	}

	// What the tests of a run printed themselves, set apart by the runner, and jest's list of what they left open. None
	// of it tells how the run went.
	namespace printedByTests {
		// How far a passage goes below the line that opens it: while lines stand further in, or up to a blank one.
		enum class extent { NONE, FURTHER_IN, TO_BLANK };

		extent openedBy(const std::string& line) {
			static const std::string OF_JEST = "~^\\s*console\\.[a-z]+(?:\\s+\\S+:\\d+)?\\s*$"
				"|^Jest has detected the following \\d+ open handles?\\b~";
			static const std::string OF_VITEST = "~^std(?:out|err) \\| \\S~";
			if(regex::matches(OF_JEST, line)) return extent::FURTHER_IN;
			if(regex::matches(OF_VITEST, line)) return extent::TO_BLANK;
			return extent::NONE;
		}

		bool isPast(extent passage, std::size_t indent, const std::string& line) {
			static const std::string NEXT_FILE = "~^ ?(?:FAIL|PASS) ~";
			const bool isBlank = text::trimmed(line).empty();
			if(passage != extent::FURTHER_IN) return passage == extent::NONE || isBlank;
			return !isBlank && (text::leadingRun(line, " \t") <= indent || regex::matches(NEXT_FILE, line));
		}

		Strings leftOutOf(const Strings& lines) {
			Strings kept;
			extent passage = extent::NONE;
			std::size_t indent = 0;
			for(const std::string& line : lines) {
				if(!isPast(passage, indent, line)) continue;
				passage = openedBy(line);
				indent = text::leadingRun(line, " \t");
				if(passage == extent::NONE) kept.push_back(line);
			}
			return kept;
		}
	}

	// Lines that tell how many tests failed, in words no format above reads.
	namespace otherSummary {
		const std::string NUMBER = "\\d+(?:,\\d{3})*";
		const std::string THING = "(?:(?:test|suite|file|spec|check|example|scenario|step|case)s?\\s+)?";
		const std::string FAILED = "(?:failed|failures?|failing|fail|errors?|errored|crashed|broken)";
		const std::string COUNT = NUMBER + "\\s+" + THING + "[a-z]+";
		// Maven's lines have one.
		const std::string LOG_LEVEL = "(?:\\s*\\[(?:error|warn(?:ing)?|info)\\])?";
		const std::string LABELLED_COUNT = "[a-z][a-z ]{0,30}[:=]\\s*" + NUMBER;
		// "unit: 5 passed, 2 errors", "Test Files  1 failed | 1 passed (2)" or "=== 1 failed, 3 passed in 0.12s ===":
		// counts and nothing else after a label.
		const std::string COUNTS = "~^" + LOG_LEVEL + "\\W*(?:[^:]{1,60}:\\s+|[\\w ]{1,40}\\s{2,})?" + COUNT
			+ "(?:(?:\\s*[,|;/]\\s*|\\s+and\\s+)" + COUNT + ")*(?:\\s*\\(\\d+\\))?(?:\\s+in\\s+[\\d.:]+\\s*[a-z]*)?"
			"(?:\\s+occurred outside of examples)?"
			"(?:\\s*\\([^()]*\\))?\\W*$~i";
		// "Tests run: 3, Failures: 1, Errors: 0, Time elapsed: 0.1 s".
		const std::string LABELLED_COUNTS = "~^" + LOG_LEVEL + "\\W*" + LABELLED_COUNT + "(?:\\s*,|\\W*$)~i";
		// Any number of them but 0.
		const std::string SOME_FAILED = "~(?<![\\d,.])(?!0+\\b)" + NUMBER + "\\s+" + THING + FAILED + "\\b|\\b" + FAILED
			+ "(?:\\s+tests?)?\\s*[:=]\\s*(?!0+\\b)\\d~i";
		// Without one of these a label may be that of a log: "upload: 2 errors".
		const std::string TELLS_OF_TESTS = "~\\b(?:pass(?:ed|es|ing)?|total|skipped|pending|todo|tests?|suites?|specs?"
			"|examples?|scenarios?|results?|summary)\\b|^(?!\\s*\\[[a-z])[^:=]*$|^[\\W\\d]*$~i";
		// The name of a test that passed may hold any words.
		const std::string PASSED_TEST = "~^\\s*(?:✓|✔|√|✅|▶|(?:ok|PASS(?:ED)?)\\b(?!:))~i";
		// What Go, Rust and Python print of a failure without a number, and the lines of GoogleTest, CTest, prove,
		// dotnet test, Swift and Deno.
		const std::string VERDICT = "~^(?:--- FAIL: |FAIL(?:ED|URES?)?!?(?:\\s*$|\\t|\\s*\\()|test result: FAILED\\b"
			"|\\[  FAILED  \\] |\\s*\\d+ FAILED TESTS?\\s*$"
			"|\\d+% tests passed, (?!0 )\\d+ tests? failed out of |The following tests FAILED:|Result: FAIL\\b"
			"|Failed!\\s+- Failed:|Test run summary: Failed!|Test Run Failed\\."
			"|\\s*Executed \\d+ tests?, with (?:\\d+ tests? skipped and )?(?!0 )\\d+ failure"
			"|✘ Test run with |\\*\\* TEST FAILED \\*\\*|FAILED \\| \\d)~";

		// Whether the line is the title of a group of tests, as jest and mocha print one over the marks of its tests.
		// One that failed below it is no reason to pass over the line.
		bool isTitle(const Strings& lines, std::size_t place) {
			static const std::string NOT_FAILED = "~^\\s*(?:✓|✔|√|✅|○|- )~";
			static const std::string FAILED_TEST = "~^\\s*(?:✕|✗|✘|✖|×|❌|\\d+\\) |(?:not ok|FAIL(?:ED)?)\\b)~";
			const std::size_t indent = text::leadingRun(lines[place], " \t");
			if(indent == 0 || regex::matches("~\\bpass~i", lines[place])) return false;
			const std::size_t lineCount = lines.size();
			bool hasTests = false;
			for(std::size_t below = place + 1; below < lineCount; below++) {
				const std::string& line = lines[below];
				if(text::trimmed(line).empty()) continue;
				if(text::leadingRun(line, " \t") <= indent) break;
				if(regex::matches(FAILED_TEST, line)) return false;
				hasTests = hasTests || regex::matches(NOT_FAILED, line);
			}
			return hasTests;
		}

		bool tellsOfFailures(const std::string& line) {
			if(regex::matches(VERDICT, line)) return true;
			if(!regex::matches(SOME_FAILED, line) || regex::matches(PASSED_TEST, line)) return false;
			if(!regex::matches(TELLS_OF_TESTS, line)) return false;
			return regex::matches(COUNTS, line) || regex::matches(LABELLED_COUNTS, line);
		}

		// The first such line, '' for none.
		std::string in(const Strings& lines) {
			const std::size_t lineCount = lines.size();
			for(std::size_t place = 0; place < lineCount; place++) {
				if(tellsOfFailures(lines[place]) && !isTitle(lines, place)) return lines[place];
			}
			return "";
		}
	}
}

std::optional<testTally> testTally::of(const Strings& printed) {
	const Strings lines = printedByTests::leftOutOf(printed);
	std::vector<const runnerFormat*> runners;
	maybeTally tally;
	for(const runnerFormat& format : RUNNERS) {
		maybeTally read = format.read(lines);
		if(!read) continue;
		runners.push_back(&format);
		tally = std::move(read);
	}
	if(runners.empty()) tally = house::read(lines);
	if(!tally) return std::nullopt;
	testTally sum;
	if(runners.size() > 1) {
		sum = sumOf(lines, runners);
	} else {
		sum = settled(*tally);
	}
	if(!runners.empty()) addHouseFailures(sum, lines);
	if(sum.failed == 0) sum.uncounted = otherSummary::in(lines);
	return sum;
}
