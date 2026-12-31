#pragma once
#include "byteStream.h"
#include "capturedTally.h"
#include "embeddedMatches.h"
#include "matchedLevels.h"
#include "nearMisses.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class lineFilter;
class searchTargets;

// The page of matches a search shows: --offset skips, --limit caps. Every file is searched to the end even past the
// cap, so the verdict counts the whole search.
class matchPage {
public:
	struct row {
		std::string path;
		// Ends in a newline.
		std::string shown;
		std::string data;
		// The line's; 0 for a row that shows no one line.
		long long number = 0;
		// Whether the row holds the whole line, so it can be an anchor.
		bool isAnchor = false;
		// Whether it is no match but shown beside one: a line around it, or what parts two groups of lines.
		bool isLabel = false;
	};
	// Which places in the file count as the text of a row standing there once more.
	enum class repeats {
		ANYWHERE,
		// Not one that cuts a word or a number short, as ERROR 3 does in ERROR 30.
		WHOLE_WORDS,
	};
	using streamOpener = std::function<std::unique_ptr<byteStream>()>;

	matchPage(long long offset, long long limit) : offset(offset), limit(limit) {}

	// Counts a match and answers whether it is on the page.
	bool admits();
	void add(row row) { rows.push_back(std::move(row)); }
	// Each match of a line is a row, so what the page counts is not what the verdict does: lines.
	void countEachMatch() { among = " of the matches"; }
	std::size_t rowCount() const { return rows.size(); }
	// Hands over the rows from here on.
	std::vector<row> takeRows(std::size_t from);
	// Marks each row from here on whose text, less spaces at its end, stands more than once in the file, in a longer
	// line too, since such a text is no anchor by itself: "  [3x pin @12]". A blank row is none in any case. The lines
	// it stands in all hold needle. The file is read once for each MB of rows.
	void tagRepeats(std::size_t from, const streamOpener& open, const std::string& needle, repeats counted);
	void cutTo(std::size_t most);
	static void print(const std::vector<row>& rows);

	bool isCapped() const { return capped; }
	// Whether there are matches before the page or past it.
	bool leavesOut() const { return seen > admitted; }
	// "; showing the first 100", "; showing 101-200" or "; none past offset 200" when the cap or an offset leaves
	// matches out.
	std::string shownWords() const;
	void writeCapNote() const;

private:
	long long offset;
	long long limit;
	long long seen = 0;
	long long admitted = 0;
	bool capped = false;
	// Follows a count of the rows shown.
	std::string among;
	std::vector<row> rows;
};

// What a search shows of its matches.
struct matchShape {
	// The lines that do not match are the matches.
	bool isInverted = false;
	bool showsMatchOnly = false;
	bool namesFiles = false;
	bool countsLines = false;
	bool tagsRepeats = false;
	bool talliesGroups = false;
	// Lines shown either side of a match.
	long long context = 0;
	// Bytes kept either side of a match, 0 for whole lines.
	long long clip = 0;
};

// What the searches of one call share. All of it must outlive them.
struct searchScope {
	const matchShape& shape;
	const lineFilter& filter;
	const searchTargets& targets;
};

// A line a search looked at.
struct searchedLine {
	// As markedLine::readFor() reads it.
	std::string_view text;
	linePlace place;
	// Whether the pattern matches it.
	bool isMatched;
	// Whether it counts as a match: the pattern does, or does not where that is what is sought, and the filter keeps it.
	bool isKept;
	// Whether PCRE gave up on a line that might count.
	bool isUnchecked;
	// Whether the filter keeps the line or gave up on it. Told of every line of an inverted search with a filter.
	bool mayPass;
};

// What a search learns for the hints on its answer.
struct matchHints {
	nearMisses misses;
	embeddedMatches embedded{"", "", false};

	void note(const searchedLine& line, const lineFilter& filter);
	// As literalMisses::join() does.
	void join(const matchHints& later, long long linesBefore);
};

// One pattern of a grep run over its files.
class patternSearch {
public:
	// The pattern is delimited; every line it matches holds needle.
	patternSearch(const std::string& pattern, const std::string& needle, const searchScope& scope, matchPage& page);

	// The hints a search that is not inverted gives, each built for the pattern as the caller wrote it.
	void watch(const nearMisses& misses, const embeddedMatches& embedded);
	// Shows the file's matches and answers how many lines they are.
	long long searchFile(const std::string& path);

	// Of an inverted search, which passes over none.
	long long linesRead() const { return lineCount; }
	// How many of those the filter keeps or gave up on, 0 for a search without one.
	long long linesPassing() const { return passingCount; }
	// How many lines of the files searched PCRE gave up on (patternLimit).
	long long uncheckedLines() const { return uncheckedCount; }
	const nearMisses& missesSeen() const { return hints.misses; }
	const embeddedMatches& insideWords() const { return hints.embedded; }
	const capturedTally& captured() const { return tally; }
	// Of a search for a number that tallies no groups.
	const capturedFields& fieldsMatched() const { return fields; }
	// None for a search that only counts.
	const matchedLevels& levelsMatched() const { return levels; }
	// The files with rows that are too large to be read again for lines that stand in them more than once.
	const Strings& untaggedFiles() const { return untagged; }
	static std::string untaggedWords(const Strings& files);

private:
	const std::string& pattern;
	std::string needle;
	const matchShape& shape;
	const lineFilter& filter;
	const searchTargets& targets;
	matchPage& page;
	matchHints hints;
	// The hints before any line is noted.
	matchHints blankHints;
	capturedTally tally;
	bool placesNumbers;
	capturedFields fields;
	matchedLevels levels;
	long long lineCount = 0;
	long long passingCount = 0;
	long long uncheckedCount = 0;
	Strings untagged;

	long long searchLines(const std::string& path);
	// The same for a large file, whose lines several threads match.
	long long searchStretches(const std::string& path, long long size);
	searchedLine lookAt(std::string_view given, const linePlace& place) const;
	// Tallies and shows a line that counts as a match, in the order of the file.
	void take(const std::string& path, std::string_view line, const linePlace& place);
	void show(const std::string& path, std::string_view line, const linePlace& place);
	void showMatchesAlone(const std::string& path, std::string_view line, const linePlace& place);
	// The match, or its first group, of each match of the line that has a text. A line PCRE gives up on after its first
	// match has none, and is counted as unchecked.
	Strings matchesWithText(std::string_view line);
	void showCount(const std::string& path, long long matchCount);
	// The file's rows are those from firstRow on.
	void tagRepeats(const std::string& path, std::size_t firstRow);
	// Puts the matches of a file on the page, in their order, with the lines around each.
	void showInContext(const std::string& path, const std::vector<matchPage::row>& matches);
	std::string contextLine(std::string_view line, const linePlace& place) const;
};
