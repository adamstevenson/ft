#include "quotedFieldNote.h"

#include "csvLine.h"
#include "decodedStream.h"
#include "files.h"
#include "regex.h"
#include "shownPath.h"
#include "tableColumnCall.h"
#include "tableRows.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>

namespace {
	// A header row's cells are names: no number, no blank, no sentence.
	const std::string COLUMN_NAME = "~^[A-Za-z_][\\w .-]*$~";
	constexpr std::size_t MIN_COLUMNS = 2;

	// A .csv or .tsv file, or one whose first row reads as a header: two or more column names. JSON Lines are read by
	// their keys, and their quotes are no CSV quotes.
	bool isTable(const std::string& path) {
		if(!files::isFile(path)) return false;
		if(tableColumnCall::isTableName(path)) return true;
		if(tableRows::isJsonLines(path)) return false;
		const Strings header = tableRows::possibleHeader(path);
		return header.size() >= MIN_COLUMNS
			&& std::all_of(header.begin(), header.end(),
				[](const std::string& name) { return regex::matches(COLUMN_NAME, name); });
	}

	// How many lines hold a field that, read with its quotes, has the delimiter inside it.
	long long splitLines(const std::string& path, char delimiter) {
		const std::unique_ptr<byteStream> stream = decodedStream::open(path);
		long long lines = 0;
		std::string_view line;
		while(stream->nextLine(line)) {
			if(line.find(csvLine::QUOTE) == text::npos) continue;
			const Strings fields = csvLine::fields(line, delimiter);
			const auto holdsDelimiter = [&](const std::string& field) { return field.find(delimiter) != text::npos; };
			if(std::any_of(fields.begin(), fields.end(), holdsDelimiter)) lines++;
		}
		return lines;
	}

	struct splitTable {
		std::string path;
		long long lines;
		char delimiter;
	};

	// The first of the paths that is a table with lines a pattern may split wrongly; nothing when there is none, or no
	// pattern to split them.
	std::optional<splitTable> firstSplitTable(const Strings& paths, const flagValues& flags) {
		if(!flags.has("--pattern")) return std::nullopt;
		for(const std::string& path : paths) {
			if(!isTable(path)) continue;
			const char delimiter = tableRows::delimiterOf(path);
			const long long lines = splitLines(path, delimiter);
			if(lines > 0) return splitTable{path, lines, delimiter};
		}
		return std::nullopt;
	}

	// "reports/orders.csv: 2 lines hold a quoted field with a comma in it, ...; ft_table {...}"
	std::string sentence(const splitTable& table, const std::string& call) {
		return shownPath::of(table.path) + ": " + quantity::of(table.lines, "line holds", "lines hold")
			+ " a quoted field with a "
			+ tableRows::delimiterWord(table.delimiter) + " in it, which a pattern over the raw text may split there and so read"
			" the wrong column" + toolMentions::advice("; ft_table reads the columns with the quotes parsed: ft_table " + call);
	}
}

std::string quotedFieldNote::forStats(const Strings& paths, const flagValues& flags, const Strings& wanted) {
	const std::optional<splitTable> table = firstSplitTable(paths, flags);
	if(!table) return "";
	return sentence(*table, tableColumnCall::forPattern(table->path, wanted));
}

std::string quotedFieldNote::forTally(const Strings& paths, const flagValues& flags) {
	const std::optional<splitTable> table = firstSplitTable(paths, flags);
	if(!table) return "";
	return sentence(*table, tableColumnCall::forTally(table->path));
}
