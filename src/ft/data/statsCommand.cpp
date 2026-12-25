#include "accessLogField.h"
#include "argParser.h"
#include "commands.h"
#include "countedFiles.h"
#include "doubledBackslashes.h"
#include "fail.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "lineNumber.h"
#include "lineSource.h"
#include "numberList.h"
#include "numberStatistics.h"
#include "numbers.h"
#include "patternLimit.h"
#include "process.h"
#include "quotedFieldNote.h"
#include "regexTools.h"
#include "tableColumnCall.h"
#include "tableColumnField.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>
#include <cmath>

namespace {
	const std::string DEFAULT_STATS = "count,sum,mean,min,median,max";
	// Past this a printed double holds no more digits.
	constexpr long long MOST_PLACES = 53;

	// What a call asks to be told of the numbers.
	struct wantedStatistics {
		Strings names;
		// Nothing when the call names none.
		std::optional<int> places;
		numberStatistics::percentiles method;
	};

	const Strings NEAREST_NAMES = {"nearest", "nearest-rank", "nearest_rank", "nearest rank"};

	numberStatistics::percentiles methodNamed(const std::string& name) {
		if(name == "linear") return numberStatistics::percentiles::LINEAR;
		if(text::isOneOf(name, NEAREST_NAMES)) return numberStatistics::percentiles::NEAREST_RANK;
		fail("--method takes linear or nearest, not " + name);
	}

	wantedStatistics wantedBy(const flagValues& flags) {
		wantedStatistics wanted;
		wanted.names = numberStatistics::wantedIn(flags.text("--stats", DEFAULT_STATS));
		if(flags.has("--round")) {
			wanted.places = static_cast<int>(std::clamp(flags.integer("--round", 0), 0LL, MOST_PLACES));
		}
		wanted.method = methodNamed(flags.text("--method", "linear"));
		return wanted;
	}

	// Numbers in the order they came, and their totals to the last digit.
	struct numberSeries {
		std::vector<double> values = {};
		numberTotals totals = {};

		bool isEmpty() const { return values.empty(); }

		void add(double value) {
			values.push_back(value);
			totals.add(value);
		}

		void add(std::string_view written, const writtenNumber::reading& read) {
			values.push_back(read.value);
			totals.add(written, read);
		}

		void join(const numberSeries& later) {
			values.insert(values.end(), later.values.begin(), later.values.end());
			totals.join(later.totals);
		}
	};

	// The numbers of the lines where and where_not keep, with the words a verdict gives them.
	struct numbersRead {
		numberSeries numbers;
		// "numbers", "values of bytes", and what one of them is.
		std::string noun;
		std::string oneNoun;
		// "12 of 40 lines (where /GET/)".
		std::string lines;
		// How the pattern was read, where that is not as it was given.
		std::string readAs;
		// The sentence when a field was asked of input with no access-log line.
		std::string noLogLines;
		Strings notes;
		long long matchedLines = 0;
		literalMisses misses = literalMisses("", "");
		std::string rotations;
		// The lines PCRE gave up on.
		long long uncheckedLines = 0;
	};

	// The numbers of one access-log field, for lineSource::count().
	struct fieldNumbers {
		accessLogField field;
		accessLogFields::place place;
		numberSeries numbers = {};

		void add(std::string_view line, long long) {
			const accessLogFields* fields = field.read(line);
			if(fields != nullptr) numbers.add(fields->number(place));
		}

		void join(const fieldNumbers& later, long long) {
			field.join(later.field);
			numbers.join(later.numbers);
		}
	};

	// One number per line, the value of the pattern's first match on it. A line it missed that holds its literal goes to
	// misses.
	struct patternNumbers {
		const lineNumber& wanted;
		const lineFilter& filter;
		literalMisses misses;
		// Whether each line is a number given directly, so that a second one on it is worth a word.
		bool isEachOne;
		numberSeries numbers = {};
		writtenForms forms = {};
		// The lines with more numbers than the one taken.
		long long fullerCount = 0;
		// The numbers with a unit that is not applied, and the first of them.
		long long unitCount = 0;
		std::string unitExample = {};
		long long readCount = 0;
		long long keptCount = 0;
		long long matchedCount = 0;
		long long textCount = 0;
		long long uncheckedCount = 0;

		void add(std::string_view line, long long index) {
			readCount++;
			const lineFilter::verdict verdict = filter.judged(line);
			if(verdict == lineFilter::verdict::UNCHECKED) uncheckedCount++;
			if(verdict != lineFilter::verdict::KEPT) return;
			keptCount++;
			const lineNumber::reading read = wanted.in(line);
			if(read.result == lineNumber::outcome::UNCHECKED) {
				uncheckedCount++;
				return;
			}
			if(read.result == lineNumber::outcome::NO_MATCH) {
				if(misses.watches() && misses.holdsLiteral(line)) misses.add(line, {"", index});
				return;
			}
			matchedCount++;
			if(!read.number.isNumber()) {
				textCount++;
				return;
			}
			numbers.add(read.written, read.number);
			forms.add(read.written, read.number);
			if(!read.unit.empty()) {
				const std::string written(read.written);
				addUnits(1, written + std::string(read.unit) + " read as " + written);
			}
			if(isEachOne && read.written != text::trimmed(line) && numberList::holdsSeveral(line)) fullerCount++;
		}

		void addUnits(long long count, const std::string& example) {
			if(unitCount == 0) unitExample = example;
			unitCount += count;
		}

		void join(const patternNumbers& later, long long linesBefore) {
			misses.join(later.misses, linesBefore);
			numbers.join(later.numbers);
			forms.join(later.forms);
			addUnits(later.unitCount, later.unitExample);
			fullerCount += later.fullerCount;
			readCount += later.readCount;
			keptCount += later.keptCount;
			matchedCount += later.matchedCount;
			textCount += later.textCount;
			uncheckedCount += later.uncheckedCount;
		}

		Strings notes() const {
			Strings notes;
			const std::string written = forms.words("value", "values");
			if(!written.empty()) notes.push_back(written);
			const std::string rounded = forms.roundedWords("value", "values");
			if(!rounded.empty()) notes.push_back(rounded);
			if(unitCount > 0) {
				notes.push_back(quantity::of(unitCount, "number is", "numbers are")
					+ " directly followed by a unit of size, which was left out (" + unitExample + ")");
			}
			if(fullerCount > 0) {
				notes.push_back(quantity::of(fullerCount, "line holds", "lines hold")
					+ " more numbers than the first, which alone was taken; a list such as [10,20,30] gives each, and"
					" pattern picks another");
			}
			if(textCount > 0) notes.push_back(quantity::of(textCount, "match is", "matches are") + " not a number; left out");
			return notes;
		}
	};

	numbersRead fieldNumbersOf(lineSource& source, const flagValues& flags, const lineFilter& filter) {
		const std::string name = flags.text("--field");
		const auto fresh = [&]() { return fieldNumbers{accessLogField(name, filter), accessLogLine::placeOf(name)}; };
		fieldNumbers counted = fresh();
		source.count(counted, fresh);
		numbersRead read;
		read.numbers = std::move(counted.numbers);
		read.noun = "values of " + name;
		read.oneNoun = "value of " + name;
		read.lines = counted.field.linesWords();
		read.noLogLines = counted.field.noLogLinesSentence();
		read.notes = counted.field.notes();
		read.uncheckedLines = counted.field.uncheckedCount();
		return read;
	}

	numbersRead patternNumbersOf(lineSource& source, const flagValues& flags,
		const lineFilter& filter, const lineNumber& wanted) {
		const auto fresh = [&]() {
			return patternNumbers{wanted, filter, literalMisses(flags.text("--pattern"), ""),
				flags.has("--numbers") && !flags.has("--pattern")};
		};
		patternNumbers counted = fresh();
		source.count(counted, fresh);
		numbersRead read;
		read.numbers = std::move(counted.numbers);
		read.noun = "numbers";
		read.oneNoun = "number";
		read.lines = filter.linesWords(counted.keptCount, counted.readCount, "line");
		read.notes = counted.notes();
		read.matchedLines = counted.matchedCount;
		read.misses = counted.misses;
		read.uncheckedLines = counted.uncheckedCount;
		return read;
	}

	lineNumber wantedNumber(const lineSource& source, const flagValues& flags) {
		if(flags.has("--pattern")) return lineNumber::matching(regexTools::delimit(flags.text("--pattern")));
		const Strings files = source.files();
		return lineNumber::first(std::none_of(files.begin(), files.end(), tableColumnCall::isTableName));
	}

	numbersRead numbersOf(lineSource& source, const flagValues& flags) {
		const lineFilter filter(flags, "");
		const lineNumber wanted = wantedNumber(source, flags);
		numbersRead read;
		if(flags.has("--field")) {
			read = fieldNumbersOf(source, flags, filter);
		} else {
			read = patternNumbersOf(source, flags, filter, wanted);
		}
		if(read.noLogLines.empty()) read.rotations = source.rotationClauses("ft_stats", {wanted.pattern()}, filter);
		return read;
	}

	// The numbers; when the pattern found none and its backslashes arrived doubled, the numbers it finds with them read as
	// one if it finds any (doubledBackslashes).
	numbersRead retriedNumbers(lineSource& source, const flagValues& flags) {
		numbersRead read = numbersOf(source, flags);
		if(!read.numbers.isEmpty()) return read;
		const std::optional<flagValues> retryFlags = doubledBackslashes::retryFlags(flags, "");
		if(!retryFlags) return read;
		const Strings patterns = doubledBackslashes::patternsOf(flags);
		numbersRead retried = numbersOf(source, *retryFlags);
		if(retried.numbers.isEmpty()) {
			read.readAs = doubledBackslashes::missedWords(patterns);
			return read;
		}
		retried.readAs = doubledBackslashes::matchedWords(patterns);
		return retried;
	}

	// Rounded, with trailing zeros dropped: 50, 2.5, 29.67. Adding 0 makes a negative zero a plain one.
	std::string formatted(double value, std::optional<int> places) {
		if(!places) return writtenNumber::shown(value);
		const std::string text = text::format("%.*f", *places, numbers::rounded(value, *places) + 0.0);
		if(*places == 0) return text;
		return text::trimRight(text::trimRight(text, "0"), ".");
	}

	// The least, the largest and the sum as ft table gives them, unless they are to be rounded to places that are sure.
	std::string formatted(const numberTotals::total& total, std::optional<int> places) {
		if(!places || total.error > std::pow(10, -*places)) return total.text();
		if(total.exact) {
			if(const std::optional<exactDecimal> rounded = total.exact->rounded(*places)) return rounded->text();
		}
		return formatted(total.nearly, places);
	}

	// Two tools give two p90s for one list; the note says which this is.
	std::string methodNote(numberStatistics::percentiles method) {
		if(method == numberStatistics::percentiles::NEAREST_RANK) {
			return "percentiles by nearest rank: the smallest number with at least N% of the numbers at or below it";
		}
		return "percentiles interpolate linearly between the two nearest ranks (numpy's default); "
			"method=nearest gives the nearest rank";
	}

	// Each statistic wanted on its own row, then how the percentiles were taken if one was.
	void emitStatistics(numberSeries numbers, const wantedStatistics& wanted) {
		numberStatistics statistics(std::move(numbers.values), numbers.totals, wanted.method);
		Strings tooLarge;
		for(const std::string& name : wanted.names) {
			const double number = statistics.statistic(name);
			if(!std::isfinite(number)) tooLarge.push_back(name);
			std::string value = formatted(number, wanted.places);
			if(const std::optional<numberTotals::total> total = numbers.totals.named(name)) {
				value = formatted(*total, wanted.places);
			}
			ftReport::row(text::padRight(name, 7) + " " + value + "\n", name + "\t" + value + "\n");
		}
		if(std::any_of(wanted.names.begin(), wanted.names.end(), numberStatistics::isPercentile)) {
			ftReport::note(methodNote(wanted.method));
		}
		const double sumError = numbers.totals.sumError();
		const bool showsSum = text::isOneOf("sum", wanted.names) || text::isOneOf("mean", wanted.names);
		if(showsSum && sumError > 0) ftReport::note(numberTotals::sumErrorWords(sumError));
		if(!tooLarge.empty()) {
			ftReport::note("not worked out, as a sum on the way goes past the largest number ft holds (1.8e308): "
				+ text::join(", ", tooLarge));
		}
	}

	// field naming a column of a CSV, TSV or JSON Lines file: the statistics of its numbers over the rows where keeps.
	int columnStats(const countedFiles& given, const flagValues& flags, const wantedStatistics& wanted) {
		numberSeries numbers;
		writtenForms forms;
		const tableColumnField column(given, flags, [&](std::string_view cell) {
			const writtenNumber::reading read = writtenNumber::of(cell);
			if(!read.isNumber()) return;
			numbers.add(cell, read);
			forms.add(cell, read);
		});
		const long long count = numbers.totals.count();
		if(count == 0) return column.noResult("numbers in");
		ftReport::verdict(quantity::of(count, "value", "values") + " of " + column.described());
		for(const std::string& note : column.notes()) ftReport::note(note);
		const std::string written = forms.words("cell", "cells");
		if(!written.empty()) ftReport::note(written);
		const std::string rounded = forms.roundedWords("cell", "cells");
		if(!rounded.empty()) ftReport::note(rounded);
		const long long others = column.cellCount() - count;
		if(others > 0) ftReport::note(quantity::of(others, "cell is", "cells are") + " empty or not a number; left out");
		emitStatistics(std::move(numbers), wanted);
		return FT_OK;
	}

	// field reads an access-log field or a table's column. One that is neither, over a table only in part or with
	// where_not, is refused with the ft_table call that reads it.
	void requireReadableField(const flagValues& flags, const Strings& paths, const Strings& wanted) {
		const std::string field = flags.text("--field");
		const Strings& logFields = accessLogLine::NUMERIC_FIELDS;
		if(!field.empty() && !text::isOneOf(field, logFields) && !flags.has("--pattern")) {
			const std::string call = tableColumnCall::forField(paths, field, flags, wanted);
			if(!call.empty()) {
				fail("field takes the access-log fields " + text::join(", ", logFields) + ", not the table column '" + field
					+ "'" + toolMentions::advice("; this call reads it: ft_table " + call));
			}
		}
		if(!field.empty() && flags.has("--pattern")) {
			fail("give field or pattern, not both: field reads an access-log field in place of a pattern");
		}
		accessLogField::requireValid(flags, logFields);
	}

	// The numbers given directly, a pattern being matched with the text as it is; nothing when only files are read.
	std::optional<std::string> givenNumbers(const flagValues& flags) {
		if(!flags.has("--numbers")) return std::nullopt;
		if(flags.has("--pattern") || flags.has("--field")) return console::input();
		return numberList::onLines(console::input());
	}

	// Where the numbers come from, for the tool's description.
	std::string sourcesWords() {
		const std::string files = "from files (the first number per line, or pattern's first group)";
		const std::string piped = toolMentions::advice("or from a command's output as an ft_pipe step: [{tool:\"run\", "
			"file:\"t.php\"}, {tool:\"stats\", pipe:\"text\", pattern:\"took (\\d+)s\"}]");
		if(piped.empty()) return files + " or from numbers";
		return files + ", from numbers, " + piped;
	}

	class statsCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::stats() {
	return std::make_unique<statsCommand>();
}

std::string statsCommand::name() const {
	return "stats";
}

std::string statsCommand::summary() const {
	return "count, total and average the numbers in files or on stdin";
}

std::string statsCommand::helpText() const {
	return "usage: ft stats [--pattern <re> | --field <name>] [--where <re>] [--stats <list>]\n"
		"                [--round <n>] <file...>\n"
		"       ft stats --numbers [flags]   (one number per stdin line)\n\n"
		"Takes the first number on each line (1,200, 2k and 1.0E-5 are each one), or pattern's first capture\n"
		"group, or with --field the status, bytes or duration (milliseconds) of each access-log line, and prints each\n"
		"statistic asked for on its own line. --where keeps only the lines that also match it,\n"
		"a PCRE or access-log fields (status>=500, path=/api/*) as tally's does. A --field that names\n"
		"a column of a CSV, TSV or JSON Lines file reads that column as ft table does, --where then\n"
		"holding ft table's conditions, and a note names the ft table call that gives it.\n\n"
		"In place of awk: 'ft stats f' sums and averages the first number of each line,\n"
		"ft stats --pattern 'took (\\d+)s' log takes the number from a text, --stats max is\n"
		"sort -n f | tail -1, and --stats p90 the 90th percentile.\n\n"
		+ argParser::optionsHelp(spec());
}

Json statsCommand::spec() const {
	return Json::object({
		{"tool", "stats"},
		{"input", "files"},
		{"coveredParams", lineSource::coveredParams("ft_stats")},
		{"data", "statistic, value"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"{dir}/notes.txt"})}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"{dir}/sub/inner.txt"})}, {"expect", "noResult"}}),
		})},
		{"description", "Count, sum, mean, min, median, max, stddev or pN percentiles of numbers in ONE call (awk): "
			+ sourcesWords() + "."},
		{"params", Json::object({
			{"files", sharedParams::param("files", Json::object({{"cli", "positional"}, {"path", true}}))},
			{"numbers", Json::object({{"type", "array"}, {"cli", "stdin"}, {"flag", "--numbers"},
				{"items", Json::object({{"type", "number"}})}, {"terse", true}, {"description", "Numbers given directly"}})},
			{"pattern", Json::object({{"type", "string"}, {"cli", "--pattern"}, {"placeholder", "re"},
				{"description", "PCRE: its first group (or match) is the number"}})},
			{"field", Json::object({{"type", "string"}, {"cli", "--field"}, {"placeholder", "name"},
				{"description", "Access-log field: status, bytes or duration (ms)"}})},
			{"where", lineFilter::param("where")},
			{"stats", Json::object({{"type", "string"}, {"cli", "--stats"}, {"placeholder", "list"}, {"terse", true},
				{"commaList", true},
				{"description", "count, sum, mean, min, max, median, stddev, p90..."}})},
			{"round", Json::object({{"type", "integer"}, {"cli", "--round"}, {"placeholder", "n"},
				{"description", "Round to n decimal places"}})},
			{"method", Json::object({{"type", "string"}, {"cli", "--method"}, {"placeholder", "name"},
				{"description", "Percentiles: linear (default) or nearest"}})},
		})},
		{"requiredOneOf", Json::list({"files", "numbers"})},
		{"synonyms", Json::object({{"file", "files"}})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

// No line holding a number is a noResult, exit 2 as grep's is, which an ft_pipe step reports as what found nothing.
int statsCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = parsed.flags;
	const wantedStatistics wanted = wantedBy(flags);
	const countedFiles given(parsed.positional);
	const Strings& paths = given.paths();
	if(!flags.has("--pattern") && tableColumnField::named(flags, paths, accessLogLine::NUMERIC_FIELDS)) {
		const int exitCode = columnStats(given, flags, wanted);
		if(exitCode != FT_OK) return exitCode;
		ftReport::note(toolMentions::advice("ft_table reads the same column: ft_table "
			+ tableColumnCall::forField(paths, flags.text("--field"), flags, wanted.names)));
		return exitCode;
	}
	requireReadableField(flags, paths, wanted.names);
	if(!flags.has("--numbers") && parsed.positional.empty()) {
		fail("usage: ft stats [flags] <file...>, or --numbers with one number per stdin line");
	}
	lineSource source(given, givenNumbers(flags));
	numbersRead read = retriedNumbers(source, flags);
	if(!read.noLogLines.empty()) return source.nothingFound(read.noLogLines);
	if(read.numbers.isEmpty()) {
		return source.nothingFound("no " + read.noun + " in " + read.lines + read.readAs
			+ source.nearMissClause(read.misses) + patternLimit::clause(read.uncheckedLines, "line", "lines")
			+ read.rotations);
	}
	ftReport::verdict(quantity::of(read.numbers.totals.count(), read.oneNoun, read.noun) + " from " + read.lines
		+ read.readAs + source.nearMissVerdictWords(read.misses, read.matchedLines));
	for(const std::string& note : read.notes) ftReport::note(note);
	if(read.uncheckedLines > 0) ftReport::note(patternLimit::words(read.uncheckedLines, "line", "lines"));
	for(const std::string& note : source.readNotes()) ftReport::note(note);
	if(!read.rotations.empty()) ftReport::note(read.rotations.substr(2));
	emitStatistics(std::move(read.numbers), wanted);
	const std::string quotedFields = quotedFieldNote::forStats(paths, flags, wanted.names);
	if(!quotedFields.empty()) ftReport::note(quotedFields);
	return FT_OK;
}
