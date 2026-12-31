#include "accessLogField.h"
#include "argParser.h"
#include "commands.h"
#include "countedFiles.h"
#include "doubledBackslashes.h"
#include "embeddedMatches.h"
#include "fail.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "lineSource.h"
#include "patternLimit.h"
#include "quotedFieldNote.h"
#include "regex.h"
#include "regexTools.h"
#include "tableColumnCall.h"
#include "tableColumnField.h"
#include "tableRows.h"
#include "toolMentions.h"
#include "valueCounts.h"
#include "wording.h"
#include "writtenNumber.h"

#include <algorithm>
#include <cmath>

namespace {
	constexpr long long DEFAULT_LIMIT = 50;

	using Entries = std::vector<const valueCounts::entry*>;

	std::string modifiersOf(const flagValues& flags) {
		if(flags.has("-i")) return "i";
		return "";
	}

	void addValue(valueCounts& counts, std::string_view value, bool foldsCase) {
		if(foldsCase) {
			counts.add(text::lower(value));
		} else {
			counts.add(value);
		}
	}

	// The count of each value on the lines where and where_not keep, with the words a verdict gives them.
	struct lineTally {
		valueCounts counts;
		// "12 of 40 lines (where /5\d\d/)".
		std::string lines;
		// " of path" for a field.
		std::string of;
		// How the patterns were read, where that is not as they were given.
		std::string readAs;
		// The sentence when a field was asked of input with no access-log line.
		std::string noLogLines;
		Strings notes;
		// How many lines gave a value.
		long long matchedLines = 0;
		// Of the lines that gave none, those that hold the pattern's literal; of those that gave one, those where it is
		// part of a longer word.
		literalMisses misses;
		embeddedMatches embedded;
		std::string rotations;
		// The lines PCRE gave up on.
		long long uncheckedLines = 0;

		lineTally(const std::string& pattern, const std::string& modifiers)
			: misses(pattern, modifiers), embedded(pattern, modifiers, false) {}
	};

	// The pattern flag as a PCRE, '' when none was given.
	std::string patternOf(const flagValues& flags) {
		if(flags.text("--pattern").empty()) return "";
		return regexTools::delimit(flags.text("--pattern"), modifiersOf(flags));
	}

	// What of a text is a value: all of it without a pattern; else the value of the first match, or of every match with
	// --all.
	struct valueRule {
		std::string pattern;
		bool everyMatch;
		bool foldsCase;

		enum class outcome {
			COUNTED, NO_MATCH,
			// PCRE gave up on the text.
			UNCHECKED
		};

		static valueRule askedBy(const flagValues& flags) {
			return {patternOf(flags), flags.has("--all"), flags.has("-i")};
		}

		outcome addTo(valueCounts& counts, std::string_view text) const {
			if(pattern.empty()) {
				addValue(counts, text, foldsCase);
				return outcome::COUNTED;
			}
			const bool isMatched = addMatches(counts, text);
			if(regex::lastFailed()) return outcome::UNCHECKED;
			if(isMatched) return outcome::COUNTED;
			return outcome::NO_MATCH;
		}

	private:
		bool addMatches(valueCounts& counts, std::string_view text) const {
			if(everyMatch) {
				const Strings values = regexTools::matchedValues(pattern, text);
				for(const std::string& value : values) addValue(counts, value, foldsCase);
				return !values.empty();
			}
			std::string_view value;
			if(!regexTools::firstValue(pattern, text, value)) return false;
			addValue(counts, value, foldsCase);
			return true;
		}
	};

	// "T(\d\d) in " before a field's name when a pattern picks the values out of that field.
	std::string patternWords(const flagValues& flags) {
		if(flags.text("--pattern").empty()) return "";
		return flags.text("--pattern") + " in ";
	}

	// The values of one field: its text on each line or row, or with a pattern what that matches in the text.
	struct fieldValues {
		valueRule rule;
		valueCounts counts = {};
		long long unmatched = 0;
		// The texts PCRE gave up on.
		long long unchecked = 0;

		void add(std::string_view text) {
			const valueRule::outcome outcome = rule.addTo(counts, text);
			if(outcome == valueRule::outcome::UNCHECKED) unchecked++;
			if(outcome == valueRule::outcome::NO_MATCH) unmatched++;
		}

		void join(const fieldValues& later) {
			counts.join(later.counts);
			unmatched += later.unmatched;
			unchecked += later.unchecked;
		}

		Strings notes(const std::string& name) const {
			if(unmatched == 0) return {};
			return {quantity::of(unmatched, "value", "values") + " of " + name + " the pattern does not match, left out"};
		}
	};

	// The values of one access-log field, for lineSource::count().
	struct fieldCounts {
		accessLogField field;
		accessLogFields::place place;
		fieldValues values;

		void add(std::string_view line, long long) {
			const accessLogFields* fields = field.read(line);
			if(fields != nullptr) values.add(fields->text(place));
		}

		void join(const fieldCounts& later, long long) {
			field.join(later.field);
			values.join(later.values);
		}
	};

	lineTally fieldTallyOf(lineSource& source, const flagValues& flags, const lineFilter& filter) {
		const std::string name = flags.text("--field");
		const auto fresh = [&]() {
			return fieldCounts{accessLogField(name, filter), accessLogLine::placeOf(name), {valueRule::askedBy(flags)}};
		};
		fieldCounts counted = fresh();
		source.count(counted, fresh);
		lineTally tally("", "");
		tally.notes = counted.field.notes();
		for(const std::string& note : counted.values.notes(name)) tally.notes.push_back(note);
		tally.counts = std::move(counted.values.counts);
		tally.of = " of " + patternWords(flags) + name;
		tally.lines = counted.field.linesWords();
		tally.noLogLines = counted.field.noLogLinesSentence();
		tally.uncheckedLines = counted.field.uncheckedCount() + counted.values.unchecked;
		return tally;
	}

	// The lines that lost the blanks around them, as they stood.
	struct trimmedLines {
		valueCounts written;

		// How many of them count as one value with a line that is written otherwise, whose counts these are.
		long long mergedCount(const valueCounts& counts) const {
			long long merged = 0;
			for(const valueCounts::entry* line : written.frequent()) {
				if(counts.countOf(text::trimmed(line->value)) > line->count) merged += line->count;
			}
			return merged;
		}

		Strings notes(const valueCounts& counts) const {
			const long long merged = mergedCount(counts);
			if(merged == 0) return {};
			return {quantity::of(merged, "line differs", "lines differ")
				+ " from others only in the blanks around them, which were left out"};
		}
	};

	// The values a pattern takes from the lines the filter keeps, or the trimmed lines, for lineSource::count().
	struct patternCounts {
		valueRule rule;
		const lineFilter& filter;
		lineTally tally;
		trimmedLines trimmed = {};
		long long readCount = 0;
		long long keptCount = 0;

		void add(std::string_view line, long long index) {
			readCount++;
			const lineFilter::verdict verdict = filter.judged(line);
			if(verdict == lineFilter::verdict::UNCHECKED) tally.uncheckedLines++;
			if(verdict != lineFilter::verdict::KEPT) return;
			keptCount++;
			if(rule.pattern.empty()) line = withoutBlanks(line);
			const valueRule::outcome outcome = rule.addTo(tally.counts, line);
			if(outcome == valueRule::outcome::UNCHECKED) {
				tally.uncheckedLines++;
				return;
			}
			if(outcome == valueRule::outcome::NO_MATCH) {
				if(tally.misses.watches() && tally.misses.holdsLiteral(line)) tally.misses.add(line, {"", index});
				return;
			}
			tally.matchedLines++;
			if(tally.embedded.watches()) tally.embedded.add(line, {"", index});
		}

		std::string_view withoutBlanks(std::string_view line) {
			const std::string_view value = text::trimmed(line);
			if(value.size() < line.size()) addValue(trimmed.written, line, rule.foldsCase);
			return value;
		}

		void join(const patternCounts& later, long long linesBefore) {
			tally.counts.join(later.tally.counts);
			tally.misses.join(later.tally.misses, linesBefore);
			tally.embedded.join(later.tally.embedded, linesBefore);
			trimmed.written.join(later.trimmed.written);
			tally.matchedLines += later.tally.matchedLines;
			tally.uncheckedLines += later.tally.uncheckedLines;
			readCount += later.readCount;
			keptCount += later.keptCount;
		}
	};

	lineTally patternTallyOf(lineSource& source, const flagValues& flags, const lineFilter& filter) {
		const auto fresh = [&]() {
			return patternCounts{valueRule::askedBy(flags), filter,
				lineTally(flags.text("--pattern"), modifiersOf(flags))};
		};
		patternCounts counted = fresh();
		source.count(counted, fresh);
		counted.tally.lines = filter.linesWords(counted.keptCount, counted.readCount, "line");
		counted.tally.notes = counted.trimmed.notes(counted.tally.counts);
		return std::move(counted.tally);
	}

	lineTally tallyOf(lineSource& source, const flagValues& flags) {
		const lineFilter filter(flags, modifiersOf(flags));
		if(flags.has("--field")) {
			lineTally tally = fieldTallyOf(source, flags, filter);
			if(tally.noLogLines.empty()) tally.rotations = source.rotationClauses("ft_tally", {}, filter);
			return tally;
		}
		const std::string pattern = patternOf(flags);
		Strings patterns;
		if(!pattern.empty()) patterns.push_back(pattern);
		lineTally tally = patternTallyOf(source, flags, filter);
		tally.rotations = source.rotationClauses("ft_tally", patterns, filter);
		return tally;
	}

	// The tally; when it found no value and a pattern's backslashes arrived doubled, the tally with them read as one if
	// that finds any (doubledBackslashes).
	lineTally retriedTally(lineSource& source, const flagValues& flags) {
		lineTally tally = tallyOf(source, flags);
		if(tally.counts.total() > 0) return tally;
		const std::optional<flagValues> retryFlags = doubledBackslashes::retryFlags(flags, modifiersOf(flags));
		if(!retryFlags) return tally;
		const Strings patterns = doubledBackslashes::patternsOf(flags);
		lineTally retried = tallyOf(source, *retryFlags);
		if(retried.counts.total() == 0) {
			tally.readAs = doubledBackslashes::missedWords(patterns);
			return tally;
		}
		retried.readAs = doubledBackslashes::matchedWords(patterns);
		return retried;
	}

	// "44 distinct, 30 when letter case is ignored: ignore_case=true counts them as one". Measured: 44 ids were reported
	// where 30 customers had been written in two cases.
	std::string distinctWords(const valueCounts& counts) {
		const std::string words = std::to_string(counts.size()) + " distinct";
		const std::size_t folded = counts.sizeInAnyCase();
		if(folded == counts.size()) return words;
		return words + ", " + std::to_string(folded)
			+ " when letter case is ignored: ignore_case=true counts them as one";
	}

	// count or value. --sort true and --sort 1 ask for the order there is without it.
	std::string orderOf(const flagValues& flags) {
		const std::string by = flags.text("--sort", "count");
		if(text::isOneOf(by, {"count", "true", "1"})) return "count";
		if(by == "value") return by;
		fail("--sort takes count (the most frequent first, as without it) or value, not " + by);
	}

	long long leastOf(const flagValues& flags) {
		return std::max(1LL, flags.integer("--min", 1));
	}

	std::string noneFrequentSentence(long long valueCount, const flagValues& flags) {
		return "no value seen " + std::to_string(leastOf(flags)) + " or more times among "
			+ quantity::of(valueCount, "value", "values");
	}

	bool isLargeWhole(const std::string& number) {
		return std::fabs(text::toReal(number)) >= writtenNumber::WHOLE_TO
			&& text::isDigits(text::trimLeft(number, " +-"));
	}

	// Values in ascending order, numbers before texts: below 0, 0 or above it. Whole numbers that a double does not
	// tell apart go by their digits, before the same number written otherwise.
	int compared(const std::string& left, const std::string& right) {
		const int order = text::compareValues(left, right);
		if(order != 0) return order;
		const bool isLeftWhole = isLargeWhole(left);
		const bool isRightWhole = isLargeWhole(right);
		if(!isLeftWhole || !isRightWhole) return static_cast<int>(isRightWhole) - static_cast<int>(isLeftWhole);
		const int byDigits = text::compareNaturally(text::trimLeft(left, " +-"), text::trimLeft(right, " +-"));
		if(text::toReal(left) < 0) return -byDigits;
		return byDigits;
	}

	// Most frequent first, ties alphabetical; or by value throughout with sort=value: numbers by size when every value is
	// one (status codes, ports, sizes), else alphabetical.
	void order(Entries& entries, const std::string& by) {
		if(by == "count") {
			std::stable_sort(entries.begin(), entries.end(), [](const auto* left, const auto* right) {
				if(left->count != right->count) return left->count > right->count;
				return compared(left->value, right->value) < 0;
			});
			return;
		}
		const bool areNumbers = std::all_of(entries.begin(), entries.end(),
			[](const auto* entry) { return text::isNumeric(entry->value); });
		std::stable_sort(entries.begin(), entries.end(), [&](const auto* left, const auto* right) {
			if(areNumbers) return compared(left->value, right->value) < 0;
			return left->value < right->value;
		});
	}

	// A row per value in their order, at most limit of them, then a note on the rest.
	void emitCounts(const Entries& entries, const flagValues& flags) {
		const std::size_t limit = static_cast<std::size_t>(std::max(1LL, flags.integer("--limit", DEFAULT_LIMIT)));
		const std::size_t shown = std::min(limit, entries.size());
		for(std::size_t index = 0; index < shown; index++) {
			const std::string count = std::to_string(entries[index]->count);
			const std::string value = onOneLine(entries[index]->value);
			ftReport::row(text::padLeft(count, 7) + "  " + value + "\n", count + "\t" + value + "\n");
		}
		if(entries.size() > limit) ftReport::note(std::to_string(entries.size() - limit) + " more; limit=N shows more");
	}

	// field naming a column of a CSV, TSV or JSON Lines file: the count of each value in it over the rows where keeps, an
	// empty cell left out.
	int columnTally(const countedFiles& given, const flagValues& flags) {
		fieldValues values = {valueRule::askedBy(flags)};
		const valueCounts& counts = values.counts;
		long long empty = 0;
		const tableColumnField column(given, flags, [&](std::string_view cell) {
			if(cell.empty()) {
				empty++;
			} else {
				values.add(cell);
			}
		});
		const std::string pattern = " of " + patternWords(flags);
		if(counts.total() == 0) {
			return column.noResult(text::trimRight("values" + pattern),
				patternLimit::clause(values.unchecked, "cell", "cells"));
		}
		Entries entries = counts.frequent(leastOf(flags));
		if(entries.empty()) return ftReport::noResult(noneFrequentSentence(counts.total(), flags));
		order(entries, orderOf(flags));
		ftReport::verdict(quantity::of(counts.total(), "value", "values") + pattern + column.described()
			+ ", " + distinctWords(counts));
		for(const std::string& note : column.notes()) ftReport::note(note);
		const std::string spaces = column.spacesWords();
		if(!spaces.empty()) ftReport::note(spaces);
		if(empty > 0) ftReport::note(quantity::of(empty, "empty cell", "empty cells") + " left out");
		for(const std::string& note : values.notes(flags.text("--field"))) ftReport::note(note);
		if(values.unchecked > 0) ftReport::note(patternLimit::words(values.unchecked, "cell", "cells"));
		emitCounts(entries, flags);
		if(values.rule.pattern.empty()) {
			ftReport::note(toolMentions::advice("ft_table counts the same column: ft_table "
				+ tableColumnCall::forColumnTally(given.paths()[0], flags.text("--field"), flags)));
		}
		return FT_OK;
	}

	class tallyCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::tally() {
	return std::make_unique<tallyCommand>();
}

std::string tallyCommand::name() const {
	return "tally";
}

std::string tallyCommand::summary() const {
	return "count how often each line, or each matched value, occurs";
}

std::string tallyCommand::helpText() const {
	return std::string("usage: ft tally [--pattern <re>] [--field <name>] ") + lineFilter::USAGE
		+ " [--all] [-i] [--min <n>]\n"
		"                [--sort count|value] [--limit <n>] <file...>\n\n"
		"Counts how often each value occurs and lists them, most frequent first. A value is\n"
		"the whole line without the blanks around it (a blank line is left out), or with --pattern\n"
		"the first capture group of its match (the whole match when it has no group), or with --field\n"
		"one field of each access-log line (Common or Combined Log Format):\n  "
		+ text::join(", ", accessLogLine::FIELDS) + ".\n"
		"--where keeps only the lines that also match it, --where-not drops those that do: grep\n"
		"before the tally, in the same call. Either may name access-log fields instead of a PCRE:\n"
		"status>=500, status=5xx, path=/api/*, several joined by commas or &&. A --field that names a\n"
		"column of a CSV, TSV or JSON Lines file counts that column's values as ft table reads them.\n"
		"--field with --pattern counts what the pattern takes from that field alone.\n\n"
		"In place of the shell: 'ft tally f' is sort f | uniq -c | sort -rn, and\n"
		"  grep -o 'status=[0-9]*' log | sort | uniq -c     ft tally --all --pattern 'status=([0-9]+)' log\n"
		"  cut -d' ' -f3 log | sort | uniq -c               ft tally --pattern '^[^ ]+ [^ ]+ ([^ ]+)' log\n"
		"--min 2 is uniq -d, --limit 5 is | head -5, and --sort value lists alphabetically.\n\n"
		+ argParser::optionsHelp(spec());
}

Json tallyCommand::spec() const {
	return Json::object({
		{"tool", "tally"},
		{"input", "files"},
		{"coveredParams", lineSource::coveredParams("ft_tally")},
		{"data", "count, value"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"--pattern", "^(\\w+)", "{dir}/notes.txt"})}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"--min", "5", "{dir}/notes.txt"})}, {"expect", "noResult"}}),
		})},
		{"description", "Count each distinct value, most frequent first (sort | uniq -c | sort -rn): "
			"whole lines, pattern's first group (else the match), or an access-log field, no regex: "
			"field=ip where=status>=500,path=/api/*. all=true counts every match on a line (grep -o); "
			"min=2 lists repeats (uniq -d)." + toolMentions::advice(" On a command's output, as an ft_pipe step: "
				"{tool:\"tally\", pipe:\"text\", pattern:\"^(PASS|FAIL)\"}.")},
		{"params", Json::object({
			{"files", sharedParams::param("files", Json::object({{"cli", "positional"}, {"path", true}, {"required", true}}))},
			{"pattern", Json::object({{"type", "string"}, {"cli", "--pattern"}, {"placeholder", "re"},
				{"description", "PCRE: its first group (or match) is the value"}})},
			{"field", Json::object({{"type", "string"}, {"cli", "--field"}, {"placeholder", "name"},
				{"description", "ip, method, path, query, status, bytes, agent, referrer..."}})},
			{"where", lineFilter::param("where")},
			{"where_not", lineFilter::param("where_not")},
			{"all", Json::object({{"type", "boolean"}, {"cli", "--all"}, {"terse", true},
				{"description", "Every match on a line"}})},
			{"ignore_case", Json::object({{"type", "boolean"}, {"cli", "-i"}, {"terse", true},
				{"description", "Ignore case, counting in lowercase"}})},
			{"min", Json::object({{"type", "integer"}, {"cli", "--min"}, {"placeholder", "n"}, {"terse", true},
				{"description", "Only values seen N times or more"}})},
			{"sort", Json::object({{"type", "string"}, {"cli", "--sort"}, {"placeholder", "order"}, {"bare", true},
				{"whenTrue", "count"}, {"description", "count (default) or value"}})},
			{"limit", Json::object({{"type", "integer"}, {"cli", "--limit"}, {"placeholder", "n"}, {"terse", true},
				{"description", "At most N values (default " + std::to_string(DEFAULT_LIMIT) + ")"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int tallyCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = parsed.flags;
	if(parsed.positional.empty()) fail("usage: ft tally [flags] <file...>");
	const std::string by = orderOf(flags);
	const countedFiles given(parsed.positional);
	const Strings& paths = given.paths();
	if(tableColumnField::named(flags, paths, accessLogLine::FIELDS)) {
		return doubledBackslashes::answered([&](const flagValues& asked) { return columnTally(given, asked); }, flags,
			modifiersOf(flags));
	}
	accessLogField::requireValid(flags, accessLogLine::FIELDS);
	lineSource source(given, std::nullopt);
	const lineTally tally = retriedTally(source, flags);
	if(!tally.noLogLines.empty()) return source.nothingFound(tally.noLogLines);
	const long long valueCount = tally.counts.total();
	if(valueCount == 0) {
		return source.nothingFound("no values" + tally.of + " in " + tally.lines + tally.readAs
			+ source.nearMissClause(tally.misses) + patternLimit::clause(tally.uncheckedLines, "line", "lines")
			+ tally.rotations);
	}
	Entries entries = tally.counts.frequent(leastOf(flags));
	if(entries.empty()) return ftReport::noResult(noneFrequentSentence(valueCount, flags));
	order(entries, by);
	ftReport::verdict(quantity::of(valueCount, "value", "values") + tally.of + " from " + tally.lines
		+ ", " + distinctWords(tally.counts) + tally.readAs + source.nearMissVerdictWords(tally.misses, tally.matchedLines)
		+ source.embeddedVerdictWords(tally.embedded));
	for(const std::string& note : tally.notes) ftReport::note(note);
	if(tally.uncheckedLines > 0) ftReport::note(patternLimit::words(tally.uncheckedLines, "line", "lines"));
	for(const std::string& note : source.readNotes()) ftReport::note(note);
	if(!tally.rotations.empty()) ftReport::note(tally.rotations.substr(2));
	emitCounts(entries, flags);
	const std::string quotedFields = quotedFieldNote::forTally(paths, flags);
	if(!quotedFields.empty()) ftReport::note(quotedFields);
	return FT_OK;
}
