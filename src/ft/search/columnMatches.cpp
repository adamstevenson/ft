#include "columnMatches.h"

#include "csvLine.h"
#include "decodedFile.h"
#include "files.h"
#include "lineFilter.h"
#include "lineScan.h"
#include "orderedMap.h"
#include "shownPath.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>

namespace {
	// Files past this size, or past the first FILES_READ matching, get no note.
	constexpr long long MOST_BYTES = 5242880;
	constexpr std::size_t FILES_READ = 3;
	constexpr std::size_t SHOWN = 5;

	struct columnCounts {
		// Column name => the matching rows with a matching cell in it.
		orderedMap<std::string, long long> columns;
		// The matching rows none of whose cells matches.
		long long spanning = 0;
	};

	char delimiterOf(const std::string& path) {
		const std::string extension = text::lower(files::extensionOf(path));
		if(extension == "csv") return ',';
		if(extension == "tsv") return '\t';
		return '\0';
	}

	void countCells(const std::vector<Strings>& rows, const Strings& header, const lineMatcher& matcher,
		columnCounts& counts) {
		std::vector<std::string_view> cells;
		for(const Strings& row : rows) cells.insert(cells.end(), row.begin(), row.end());
		const std::vector<bool> isMatched = matcher.matchesAmong(cells);
		auto cell = isMatched.begin();
		for(const Strings& row : rows) {
			bool hasCellMatch = false;
			const std::size_t cellCount = row.size();
			for(std::size_t index = 0; index < cellCount; index++, ++cell) {
				if(!*cell) continue;
				counts.columns[header[index]]++;
				hasCellMatch = true;
			}
			if(!hasCellMatch) counts.spanning++;
		}
	}

	// Nothing counted for a file that is no CSV or TSV.
	columnCounts tally(const std::string& path, const lineMatcher& matcher, const lineFilter& filter) {
		columnCounts counts;
		const char delimiter = delimiterOf(path);
		if(delimiter == '\0' || files::size(path) > MOST_BYTES) return counts;
		// Decoded as the search decodes it: a Latin-1 file read as bytes never matched a pattern holding é.
		const std::string content = decodedFile::text(path);
		const std::size_t headerEnd = std::min(content.find('\n'), content.size());
		const Strings header = csvLine::fields(text::trimRight(std::string_view(content).substr(0, headerEnd), "\r"),
			delimiter);
		if(header.size() < 2) return counts;
		std::vector<Strings> rows;
		matcher.each(content, [&](long long number, std::string_view line) {
			if(number == 1 || !filter.keeps(line)) return;
			rows.push_back(csvLine::fields(line, delimiter));
			rows.back().resize(std::min(rows.back().size(), header.size()));
		});
		countCells(rows, header, matcher, counts);
		return counts;
	}

	// Measured: ^[^,]*,[^é]*é, written to count the names holding é, matched across the comma into the city and gave 10
	// for 9, with no column named, since no one cell matches a pattern that spans cells.
	std::string spanningWords(const std::string& path, long long spanning) {
		if(spanning == 0) return "";
		return "; in " + shownPath::of(path) + " " + quantity::of(spanning, "matching line matches", "matching lines match")
			+ " only across a column boundary, so the count is of lines, not of one column's cells"
			+ toolMentions::advice(": ft_table where=\"<column>~<pattern>\" tests one column");
	}
}

std::string columnMatches::verdictWords(const Strings& paths, const lineMatcher& matcher, const lineFilter& filter,
	const Strings& bares) {
	std::string words;
	// Which of several patterns the column holds is not known here.
	std::string sought = "<pattern>";
	if(bares.size() == 1) sought = bares[0];
	const std::size_t readCount = std::min(paths.size(), FILES_READ);
	for(std::size_t index = 0; index < readCount; index++) {
		const std::string& path = paths[index];
		columnCounts counts = tally(path, matcher, filter);
		words += spanningWords(path, counts.spanning);
		if(counts.columns.empty()) continue;
		counts.columns.sort([](const auto& left, const auto& right) { return left.second > right.second; });
		Strings shown;
		for(const auto& [column, count] : counts.columns) {
			if(shown.size() < SHOWN) shown.push_back(column + " (" + std::to_string(count) + ")");
		}
		std::string noun = "column";
		if(counts.columns.size() > 1) noun = "columns";
		words += "; " + shownPath::of(path) + " has a header row; the matches fall in " + noun + " " + text::join(", ", shown)
			+ toolMentions::advice("; ft_table where=\"" + counts.columns.front().first + "~" + sought
				+ "\" counts the rows by column");
	}
	return words;
}
